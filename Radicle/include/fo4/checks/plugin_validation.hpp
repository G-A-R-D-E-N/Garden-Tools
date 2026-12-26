#pragma once

#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <functional>
#include <mutex>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <unordered_map>
#include <vector>

#include "fo4/core/formid.hpp"
#include "fo4/core/plugin_key.hpp"
#include "fo4/core/signature.hpp"
#include "fo4/plugin_core/container.hpp"

namespace fo4 {

enum class CheckCode {
  invalid_master_index,
  unresolved_link,
  wrong_target_type,
  deleted_target,
  circular_leveled_list,
  schema_preflight,
  branch_starting_topic_not_dial,
  topic_children_not_dial,
  deleted_record_content,
  partial_form_content,
  light_object_id_overflow,
  internal_form_id_mismatch,
  invalid_condition,
  injected_record,
  unsupported_vmad_property,
  results_truncated,
  dialogue_info_count_mismatch,
  dialogue_previous_info_cycle,
  dialogue_previous_info_topic_mismatch,
  dialogue_branch_quest_mismatch,
  dialogue_branch_category_invalid,
  scene_parent_quest_missing,
  scene_action_topic_not_dial,
  scene_action_phase_out_of_range,
  scene_action_alias_unknown,
  scene_action_index_order,
  unresolved_string_id,
  unexpected_subrecord,
  duplicate_form_id,
  null_reference,
  none_reference,
  required_subrecord_missing,
  non_persistent_target,
  flst_invalid_entry,
  quest_owned_package,
  not_a_door_reference,
  alias_forced_none,
  quest_not_in_story_manager,
  condition_stage_invalid,
  perk_rank_exceeds,
  morph_index_not_found,
  face_morph_index_not_found,
  tint_layer_index_not_found,
  race_unresolved_for_index,
  event_enum_invalid,
  face_npc_cycle,
};

enum class CheckSeverity {
  warning,
  error,
};

struct CheckFinding {
  CheckCode code{CheckCode::unresolved_link};
  CheckSeverity severity{CheckSeverity::error};
  PluginKey plugin;
  FormKey record;
  Signature subrecord{};
  std::size_t offset{0};
  FormKey target;
  std::string message;
  std::string detail;
};

namespace localization {
struct LocalizationTables;
}

struct CheckOptions {
  std::vector<PluginKey> plugins;
  std::size_t limit{0};
  // Constraint: a table set must describe one plugin, so it applies only while a single localized plugin is in scope.
  const localization::LocalizationTables* localization_tables{nullptr};
  bool unexpected_subrecords{false};
  bool suppress_unloaded_master_links{false};
  std::vector<FormKey> records;
  std::vector<Signature> signatures;
};

struct CheckRunSummary {
  bool truncated{false};
};

struct QuestCheckRequest {
  PluginKey plugin;
  FormKey quest;
  std::size_t limit{0};
};

std::string_view check_code_name(CheckCode code) noexcept;
std::string_view check_severity_name(CheckSeverity severity) noexcept;

std::vector<std::vector<FormKey>> find_leveled_list_cycles(
    std::span<const Plugin* const> load_order);

std::vector<CheckFinding> check_load_order(std::span<const Plugin* const> load_order,
                                           const CheckOptions& options = {},
                                           CheckRunSummary* summary = nullptr);

std::vector<CheckFinding> check_quest(std::span<const Plugin* const> load_order,
                                      const QuestCheckRequest& request,
                                      CheckRunSummary* summary = nullptr);

}  // namespace fo4

namespace fo4 {

inline constexpr std::size_t kDuplicateFormIdHeaderLength = 24;
inline constexpr int kDuplicateFormIdMaxGroupDepth = 128;

struct DuplicateFormIdEntry {
  std::uint32_t raw_form_id{0};
  std::size_t count{0};
  std::vector<std::string> record_types;
};

struct DuplicateFormIdScanResult {
  std::vector<DuplicateFormIdEntry> duplicates;
  std::optional<std::string> error;
  bool is_io_error{false};
};

DuplicateFormIdScanResult scan_duplicate_form_ids(std::span<const std::byte> bytes);
DuplicateFormIdScanResult scan_duplicate_form_ids_file(const std::filesystem::path& path);

class DuplicateFormIdCache {
 public:
  DuplicateFormIdScanResult scan(const std::filesystem::path& path);
  std::optional<DuplicateFormIdScanResult> try_get_cached(const std::filesystem::path& path);
  void invalidate(const std::filesystem::path& path);

  using BeforePublishHook = std::function<void()>;
#ifdef FO4_TEST_HOOKS
  void set_before_publish_hook_for_test(BeforePublishHook hook);
#endif

 private:
  struct FileStamp {
    std::uint64_t file_size{0};
    std::int64_t last_write_ns{0};
    std::uint64_t generation{0};

    bool operator==(const FileStamp& other) const noexcept = default;
  };

  struct CacheEntry {
    FileStamp stamp;
    DuplicateFormIdScanResult result;
  };

  static std::string cache_key(const std::filesystem::path& path);
  static bool try_stat(const std::filesystem::path& path,
                       std::uint64_t& out_size,
                       std::int64_t& out_write_ns);
  std::uint64_t current_generation_locked(const std::string& key) const;

  std::mutex mutex_;
  std::unordered_map<std::string, CacheEntry> entries_;
  std::unordered_map<std::string, std::uint64_t> generations_;
  BeforePublishHook before_publish_hook_;
};

}  // namespace fo4

namespace fo4 {

enum class RecordChange {
  added,
  removed,
  changed,
};

struct RecordDiff {
  FormKey key;
  Signature signature{};
  RecordChange change{RecordChange::changed};
  bool header_changed{false};
  bool placement_changed{false};
  std::vector<Signature> changed_subrecords{};
};

std::vector<RecordDiff> diff_plugins(const Plugin& before, const Plugin& after);

}  // namespace fo4

namespace fo4::checks {

enum class ValidationSeverity {
  info = 0,
  warning = 1,
  error = 2,
};

std::string_view validation_severity_name(ValidationSeverity severity);

bool parse_validation_severity(std::string_view text, ValidationSeverity& out);

struct ValidationProfileEntry {
  std::string name;
  std::filesystem::path path;
};

struct ValidationFinding {
  std::string code;
  ValidationSeverity severity{ValidationSeverity::error};
  std::string form_key;
  std::string editor_id;
  std::string record_type;
  std::string field;
  std::string message;
};

struct ValidationReport {
  std::vector<ValidationFinding> findings;
  std::size_t errors{0};
  std::size_t warnings{0};
  std::size_t infos{0};

  bool clean() const noexcept { return errors == 0; }

  void add(std::string code,
           ValidationSeverity severity,
           std::string form_key,
           std::string editor_id,
           std::string record_type,
           std::string field,
           std::string message,
           ValidationSeverity minimum = ValidationSeverity::info);

  void sort();
};

struct ContractRecordAssertion {
  std::string form_key;
  std::string editor_id;
  std::string type;
  std::string invalid_identifier_key;
};

struct ContractGlobalAssertion {
  std::string form_key;
  std::string editor_id;
  std::string type;
  std::string invalid_identifier_key;
};

struct ContractVmadPropertyAssertion {
  std::string name;
  std::string form_key;
};

struct ContractVmadAssertion {
  std::string record;
  std::string script;
  std::vector<ContractVmadPropertyAssertion> properties;
};

struct ContractRequiredFieldAssertion {
  std::string form_key;
  std::string editor_id;
  std::string field;
  std::string invalid_identifier_key;
};

struct ValidationContract {
  std::vector<ContractRecordAssertion> records;
  std::vector<ContractGlobalAssertion> globals;
  std::vector<ContractVmadAssertion> vmad;
  std::vector<ContractRequiredFieldAssertion> required_fields;
};

struct PluginValidationOptions {
  const fo4::Plugin* plugin{nullptr};
  const std::vector<ValidationProfileEntry>* profile{nullptr};
  const ValidationContract* contract{nullptr};
  ValidationSeverity minimum{ValidationSeverity::info};
};

void validate_plugin_contract(const fo4::Plugin& plugin,
                              const ValidationContract& contract,
                              ValidationSeverity minimum,
                              ValidationReport& report);

ValidationReport validate_plugin(const PluginValidationOptions& options);

}  // namespace fo4::checks

namespace fo4 {

struct UnreachableRecord {
  FormKey key;
  Signature signature{};
};

std::vector<UnreachableRecord> find_unreachable(std::span<const Plugin* const> load_order,
                                                std::size_t plugin_index);

}  // namespace fo4

namespace fo4 {

enum class StructEditStatus {
  updated,
  unchanged,
  record_missing,
  subrecord_missing,
  unsupported,
};

// Invariant: only the optional structs xedit_optional_structs() lists can be reset; ordinal counts that signature within the record.
bool can_reset_record_struct(const Plugin& plugin, const FormKey& record_key, Signature subrecord, std::size_t ordinal);
StructEditStatus reset_record_struct(Plugin& plugin, const FormKey& record_key, Signature subrecord, std::size_t ordinal);

// Invariant: only the decider-less subrecord unions in struct_edit.cpp can change member; previous steps backwards and both wrap.
bool can_change_record_union_member(const Plugin& plugin, const FormKey& record_key, Signature subrecord, std::size_t ordinal);
StructEditStatus change_record_union_member(Plugin& plugin, const FormKey& record_key, Signature subrecord,
                                            std::size_t ordinal, bool previous);

}  // namespace fo4
