#pragma once

#include <cstddef>
#include <cstdint>
#include <expected>
#include <filesystem>
#include <functional>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace fo4::papyrus::log {

inline constexpr std::uint64_t k_max_log_bytes = 32ull * 1024ull * 1024ull;
inline constexpr std::size_t k_max_groups = 2000;
inline constexpr std::size_t k_max_frames = 64;
inline constexpr std::size_t k_max_group_refs = 16;

enum class Level : std::uint8_t {
  info,
  warning,
  error,
};

enum class Category : std::uint8_t {
  none_call,
  missing_script,
  missing_property,
  bind_failed,
  vm_suspended,
  stack_dump,
  other,
};

struct CategoryInfo {
  Category id;
  std::string_view key;
  std::string_view title;
  std::string_view hint;
};

std::span<const CategoryInfo> categories();
const CategoryInfo& category_info(Category id);

struct Frame {
  std::string descriptor;
  std::optional<std::uint32_t> form_id;
  std::string script;
  std::string function;
  std::string source_file;
  std::uint32_t line{0};
};

struct Group {
  Level level{Level::info};
  Category category{Category::other};
  std::string message;
  std::size_t count{0};
  std::size_t first_line{0};
  std::size_t last_line{0};
  std::string first_time;
  std::string last_time;
  std::vector<Frame> stack;
  std::vector<std::string> scripts;
  std::vector<std::uint32_t> form_ids;
};

struct ParsedLog {
  std::size_t lines{0};
  std::size_t errors{0};
  std::size_t warnings{0};
  std::size_t info{0};
  std::size_t dropped_events{0};
  std::vector<Group> groups;
};

ParsedLog parse_papyrus_log(std::string_view text);

struct LogText {
  std::string text;
  bool truncated{false};
};

LogText read_papyrus_log_text(const std::filesystem::path& path, std::uint64_t max_bytes = k_max_log_bytes);

}  // namespace fo4::papyrus::log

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

namespace fo4::papyrus {

struct SourceSearchHit {
    std::filesystem::path path;
    std::string script;
    std::size_t line{0};
    std::string text;
};

struct SourceSearchResult {
    std::vector<SourceSearchHit> hits;
    bool truncated{false};
    bool cancelled{false};
    std::size_t files_scanned{0};
};

// Constraint: roots are listed highest priority first; a relative path already seen in an earlier root is skipped.
SourceSearchResult search_papyrus_sources(std::span<const std::filesystem::path> roots,
                                          const std::string& text,
                                          std::size_t limit,
                                          const std::function<bool()>& cancelled = {});

}

namespace fo4::papyrus {

struct SummaryParameter {
    std::string name;
    std::string type;
    bool isArray{false};
};

struct SummaryFunction {
    std::string name;
    std::string state;
    bool isNative{false};
    bool isEvent{false};
};

struct SummaryEvent {
    std::string name;
    std::string state;
    bool isCustom{false};
    std::vector<SummaryParameter> parameters;
};

struct SummaryProperty {
    std::string name;
    bool isAuto{false};
};

struct SourceSummary {
    bool ok{true};
    int errorLine{0};
    int errorColumn{0};
    std::string errorMessage;
    std::string name;
    std::string extends;
    std::string autoState;
    std::vector<std::string> imports;
    std::vector<SummaryProperty> properties;
    std::vector<std::string> states;
    std::vector<SummaryFunction> functions;
    std::vector<SummaryEvent> events;
};

SourceSummary summarizeSource(std::string_view text);

}  // namespace fo4::papyrus

namespace fo4::archive {
class AssetResolver;
}

namespace fo4::env {
class Environment;
}

namespace fo4::papyrus::log {

enum class FormStatus : std::uint8_t {
  resolved,
  created,
  outside_load_order,
  record_missing,
};

struct ResolvedForm {
  std::uint32_t raw{0};
  FormStatus status{FormStatus::outside_load_order};
  std::string form_key;
  std::string signature;
  std::string editor_id;
  std::string winner_plugin;
  bool deleted{false};
  std::size_t override_count{0};
};

enum class ScriptStatus : std::uint8_t {
  loose,
  archive,
  missing,
  invalid,
  unchecked,
};

struct ResolvedScript {
  std::string name;
  ScriptStatus status{ScriptStatus::unchecked};
  std::string archive;
  bool shadows_archive{false};
};

struct LogAnalysis {
  ParsedLog log;
  std::vector<ResolvedScript> scripts;
  std::vector<ResolvedForm> forms;
  bool scripts_checked{false};
  std::vector<std::string> warnings;
};

// Requires: the environment must be the load order of the session that wrote the log; assets may be null.
LogAnalysis analyze_papyrus_log(ParsedLog log, const env::Environment& environment, const archive::AssetResolver* assets);

}  // namespace fo4::papyrus::log
