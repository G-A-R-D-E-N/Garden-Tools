#pragma once

#include <cstddef>
#include <cstdint>
#include <expected>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace fo4::papyrus {

enum class QuestFragmentActionKind { Display, Complete, SetStage, Code };

struct QuestFragmentAction {
    QuestFragmentActionKind kind{};
    std::uint16_t value{};
    std::optional<bool> visible{};
    std::optional<bool> force{};
    std::optional<bool> completed{};
    std::string code{};
    std::optional<std::string> kmyQuest{};
};

// Constraint: a Code action holds statements for the fragment body; the text must parse as the body of one function with nothing else around it.
// Constraint: a fragment names at most one kmyQuest type, because the generator declares kmyQuest once at the top of the function.
inline constexpr std::size_t kMaxQuestFragmentCode = 65536;

std::expected<std::string, std::string> updateQuestFragmentSource(
    std::string_view source, std::string_view scriptName, std::uint16_t stage, std::uint32_t index,
    const std::vector<QuestFragmentAction>& actions);

bool isManagedQuestFragmentSource(std::string_view source);

bool isManagedTopicInfoFragmentSource(std::string_view source);

std::string topicInfoFragmentFunction(bool end);

// Constraint: a topic info fragment is Fragment_Begin or Fragment_End(ObjectReference akSpeakerRef) in a script that extends TopicInfo; it declares akSpeaker, and kmyQuest from GetOwningQuest() when a type is given, as the Creation Kit does.
std::expected<std::string, std::string> updateTopicInfoFragmentSource(
    std::string_view source, std::string_view scriptName, bool end, std::string_view code,
    const std::optional<std::string>& kmyQuest);

enum class RecordFragmentKind { TopicInfo, Scene, Package, Terminal, Perk };

bool isManagedRecordFragmentSource(RecordFragmentKind kind, std::string_view source);

// Constraint: a whole-scene fragment is Fragment_Begin or Fragment_End; a phase fragment numbers the phase from 1, as Fragment_Phase_01_Begin for VMAD phase index 0.
std::string sceneFragmentFunction(std::optional<std::uint32_t> phase, bool end);

// Requires: event is 0 (begin), 1 (end) or 2 (change), the PACK VMAD fragment flag bits.
std::string packageFragmentFunction(std::uint32_t event);

// Constraint: a terminal fragment is named for the menu item's ITID, as Fragment_Terminal_03 for item 3.
std::string terminalFragmentFunction(std::uint32_t item);

// Constraint: a perk fragment is named for the stored fragment index, as Fragment_Entry_00 for index 0.
std::string perkFragmentFunction(std::uint32_t entry);

// Constraint: terminal fragments take ObjectReference akTerminalRef and perk fragments take ObjectReference akTargetRef and Actor akActor, as the Creation Kit writes them; neither has an owning quest, so neither takes kmyQuest.
// Constraint: scene fragments take no parameters and package fragments take Actor akActor, as the Creation Kit writes them; both declare kmyQuest from GetOwningQuest() when a type is given.
std::expected<std::string, std::string> updateRecordFragmentSource(
    RecordFragmentKind kind, std::string_view source, std::string_view scriptName, std::string_view function,
    std::string_view code, const std::optional<std::string>& kmyQuest);

std::expected<std::string, std::string> removeQuestFragmentSource(
    std::string_view source, std::string_view scriptName, std::uint16_t stage, std::uint32_t index);

}
