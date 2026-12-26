#pragma once

#include "fo4/schema/form_links.hpp"

#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <map>
#include <memory>
#include <span>
#include <string>
#include <string_view>
#include <vector>

#include "fo4/core/formid.hpp"
#include "fo4/core/plugin_key.hpp"
#include "fo4/core/signature.hpp"
#include "fo4/plugin_core/container.hpp"
#include "fo4/plugin_core/reader.hpp"
#include "fo4/text/encoding.hpp"

namespace fo4 {

struct IdenticalToPreviousOverride {
  FormKey key;
  Signature signature{};
  PluginKey previous;
};

std::vector<IdenticalToPreviousOverride> find_identical_to_previous_override(
    std::span<const Plugin* const> load_order,
    std::size_t plugin_index,
    std::size_t limit = 0,
    bool exact_only = false);

std::size_t remove_identical_to_previous_override(Plugin& plugin,
                                                  std::span<const Plugin* const> load_order,
                                                  std::size_t plugin_index);

}

namespace fo4 {

RuntimeFormIdContext build_runtime_form_id_context(
    std::span<const Plugin* const> load_order);

}  // namespace fo4

namespace fo4 {

class LoosePlugins {
public:
  void replace(std::string_view name, std::shared_ptr<Plugin> plugin);
  void release(std::string_view name);
  void set_editable(std::string_view name, std::shared_ptr<Plugin> plugin);
  std::shared_ptr<Plugin> get(std::string_view name) const;
  std::shared_ptr<const RecordIndex> index(std::string_view name);
  bool has_index(std::string_view name) const;

private:
  struct NameLess {
    bool operator()(const std::string& a, const std::string& b) const noexcept {
      return text::compare_folded(a, b) < 0;
    }
  };
  std::map<std::string, std::shared_ptr<Plugin>, NameLess> loose_;
  std::map<std::string, std::shared_ptr<Plugin>, NameLess> editable_;
  struct IndexedPlugin {
    explicit IndexedPlugin(const Plugin& plugin) : snapshot(plugin), index(snapshot) {}
    Plugin snapshot;
    RecordIndex index;
  };
  std::map<std::string, std::shared_ptr<IndexedPlugin>, NameLess> indexes_;
};

}

namespace fo4 {

struct IdenticalToMaster {
  FormKey key;
  Signature signature{};
  PluginKey previous;
};

struct DeletedRecordCounts {
  std::size_t records{0};
  std::size_t references{0};
  std::size_t navmeshes{0};
};

inline constexpr bool k_itm_cleaner_exact_only = false;

std::vector<IdenticalToMaster> find_identical_to_master(std::span<const Plugin* const> load_order,
                                                        std::size_t plugin_index,
                                                        std::size_t limit = 0,
                                                        bool exact_only = k_itm_cleaner_exact_only);

std::size_t remove_records(Plugin& plugin, std::span<const FormKey> keys);

enum class InjectedCleanupStatus { updated, no_injected_references, unsupported };
InjectedCleanupStatus cleanup_injected_form_list(std::span<Plugin*> load_order,
                                                  std::size_t plugin_index,
                                                  const FormKey& key);

DeletedRecordCounts count_deleted_records(const Plugin& plugin);

struct EslEligibility {
  std::size_t native_records{0};
  std::size_t out_of_range{0};
  std::size_t capacity{0xFFE};

  [[nodiscard]] bool ids_fit_light_range() const noexcept { return out_of_range == 0; }
  [[nodiscard]] bool can_fit() const noexcept { return native_records <= capacity; }
};

EslEligibility esl_eligibility(const Plugin& plugin);

struct EslSlotRange {
  std::uint32_t first{0};
  std::uint32_t last{0};
  std::size_t capacity{0};
};

EslSlotRange esl_slot_range(const Plugin& plugin);

enum class EslVerdict { already_light, eligible, needs_compaction, cannot };

struct PluginHealth {
  PluginKey key;
  bool master{false};
  bool light{false};
  EslVerdict esl{EslVerdict::cannot};
  std::string esl_reason;
  EslEligibility eligibility;
  bool cleaning_scanned{false};
  std::size_t itm{0};
  DeletedRecordCounts deleted;
  std::string error;
};

// Constraint: read-only; itm must equal what the cleaner removes (prefix load order, k_itm_cleaner_exact_only comparison); an empty scan_cleaning scans every plugin, otherwise only the indexes set to true.
std::vector<PluginHealth> scan_load_order_health(std::span<const Plugin* const> load_order,
                                                 std::span<const bool> scan_cleaning = {});

struct EslCompactionBlocker {
  FormKey key;
  Signature signature{};
  bool nested{false};
};

enum class EslCompactionStatus {
  compacted,
  already_compatible,
  capacity_exceeded,
  blocked_nested_records,
  rekey_failed,
};

struct EslCompactionResult {
  EslCompactionStatus status{EslCompactionStatus::already_compatible};
  std::size_t remapped{0};
  std::uint32_t next_form_id{0};
  std::vector<EslCompactionBlocker> blockers;
};

EslCompactionResult compact_to_esl(Plugin& plugin);

struct CleanDeletedResult {
  std::size_t undeleted{0};
  std::size_t skipped{0};
  std::size_t not_reference{0};
};

// Constraint: clears Deleted and sets Initially Disabled on deleted placed references only; an undecodable record or a reference with no NAME is counted as skipped and any other deleted record as not_reference, both left unchanged.
CleanDeletedResult clean_deleted_records(Plugin& plugin);

enum class RenumberAllStatus {
  renumbered,
  unchanged,
  no_records,
  blocked_nested_records,
  out_of_range,
  rekey_failed,
};

struct RenumberAllResult {
  RenumberAllStatus status{RenumberAllStatus::no_records};
  std::size_t renumbered{0};
  std::vector<FormKey> blockers;
};

// Constraint: assigns start_local, start_local + 1, ... to the plugin's own records in their current local-ID order and rewrites every in-plugin link; nothing changes unless every record fits.
RenumberAllResult renumber_all_local_records(Plugin& plugin, std::uint32_t start_local);

}  // namespace fo4

namespace fo4 {

void stamp_master_kinds_from_files(
    Plugin& plugin,
    std::span<const std::filesystem::path> master_paths);

}  // namespace fo4

namespace fo4 {

struct MasterUsage {
  std::vector<std::size_t> references;
  std::size_t records_with_incomplete_vmad{0};
  std::size_t unclaimed_link_payloads{0};
  std::size_t undecodable_records{0};

  [[nodiscard]] bool complete() const noexcept {
    return records_with_incomplete_vmad == 0 && undecodable_records == 0;
  }
};

MasterUsage scan_master_usage(const Plugin& plugin, const FormLinkTypeLookup& type_lookup = {});

std::vector<MasterDescriptor> used_masters(const Plugin& plugin, const MasterUsage& usage);

}  // namespace fo4
