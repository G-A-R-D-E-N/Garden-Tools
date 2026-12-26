#pragma once

#include <cstddef>
#include <cstdint>
#include <expected>
#include <functional>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

#include "fo4/core/formid.hpp"
#include "fo4/core/plugin_key.hpp"
#include "fo4/plugin_core/container.hpp"

namespace fo4 {

struct InnrRule {
  std::string text;
  std::vector<FormKey> keywords;
  bool has_keyword_size{false};
  bool has_property{false};
  float property_value{0.0F};
  std::uint8_t property_target{0};
  std::uint8_t property_operator{0};
  bool has_name_index{false};
  std::uint16_t name_index{0};
};

struct InnrRuleset {
  std::vector<InnrRule> rules;
};

struct InnrRecord {
  FormKey key;
  std::string editor_id;
  bool has_target{false};
  std::uint32_t target{0};
  std::vector<InnrRuleset> rulesets;
};

struct InnrMergeCounts {
  std::size_t added{0};
  std::size_t replaced{0};
};

// Constraint: fails closed; a record that cannot be read exactly is refused, never partly read.
std::expected<InnrRecord, std::string> read_innr_record(const Plugin& plugin, const Record& record);

// Requires: every keyword owner is already a master of the destination (or the destination itself).
std::vector<Subrecord> write_innr_subrecords(const InnrRecord& record, const PluginFormIdContext& destination);

// Requires: versions is non-empty and in load order; the later version wins a conflict.
InnrRecord merge_innr_records(std::span<const InnrRecord> versions, InnrMergeCounts* counts = nullptr);

bool same_innr_content(const InnrRecord& a, const InnrRecord& b);

enum class InnrStatus {
  ok,
  invalid_input,
  failed,
};

// Invariant: a null record key means the skip is about the whole plugin or document.
struct InnrSkip {
  FormKey key;
  PluginKey plugin;
  std::string reason;
};

struct InnrMergeEntry {
  FormKey key;
  std::string editor_id;
  std::vector<PluginKey> contributors;
  std::size_t rules_total{0};
  std::size_t rules_added{0};
  std::size_t rules_replaced{0};
  bool replaces_patch_record{false};
  bool winner_complete{false};
};

struct InnrMergeReport {
  InnrStatus status{InnrStatus::invalid_input};
  std::string message;
  std::vector<InnrMergeEntry> entries;
  std::vector<InnrSkip> skipped;
  std::size_t single_source{0};
  std::size_t written{0};
};

struct InnrHost {
  std::function<void(Plugin&, const PluginKey&)> ensure_master;
};

// Constraint: patch changes only when apply is true and the status is ok.
InnrMergeReport merge_innr_into_patch(Plugin& patch, std::span<const Plugin* const> sources, bool apply,
                                      const InnrHost& host);

struct InnrExport {
  InnrStatus status{InnrStatus::invalid_input};
  std::string message;
  std::string json;
  std::size_t records{0};
  std::vector<InnrSkip> skipped;
};

// Constraint: each record is the merge of its versions across the given plugins in load order.
InnrExport export_innr_json(std::span<const Plugin* const> plugins);

struct InnrImportEntry {
  FormKey key;
  std::size_t rules_total{0};
  bool unchanged{false};
};

struct InnrImportReport {
  InnrStatus status{InnrStatus::invalid_input};
  std::string message;
  std::vector<InnrImportEntry> entries;
  std::vector<InnrSkip> skipped;
  std::size_t written{0};
};

// Requires: load_order holds the plugins that own the imported records.
InnrImportReport import_innr_json(Plugin& patch, std::span<const Plugin* const> load_order,
                                  std::string_view json_text, bool apply, const InnrHost& host);

}  // namespace fo4

namespace fo4 {

struct PluginDeltaResult {
  Plugin plugin;
  std::size_t kept{0};
  std::size_t removed_identical{0};
  std::size_t deleted_added{0};
  std::size_t skipped_nested_deleted{0};
};

struct PluginDeltaOptions {
  bool add_deleted{true};
  bool require_same_masters{true};
};

// Requires: with require_same_masters or add_deleted both plugins list the same masters in the same order, otherwise it
// throws std::invalid_argument.
PluginDeltaResult create_plugin_delta(const Plugin& older, const Plugin& newer,
                                      const PluginDeltaOptions& options = {});

}  // namespace fo4

namespace fo4 {

enum class MatrixCellStatus : std::uint8_t {
  not_defined = 0,
  only = 1,
  master = 2,
  identical = 3,
  win = 4,
  override_same = 5,
  lose = 6,
};

std::string_view matrix_cell_status_name(MatrixCellStatus status) noexcept;

struct RawSubrecordMatrixRow {
  std::string signature;
  std::size_t ordinal{0};
  std::vector<std::string> values;
  std::vector<MatrixCellStatus> statuses;
  bool differs{false};
};

struct RawSubrecordMatrix {
  std::vector<std::optional<std::size_t>> subrecord_counts;
  bool counts_differ{false};
  std::vector<RawSubrecordMatrixRow> rows;
};

std::size_t count_changed_subrecords(const Record* previous, const Record* current);

std::string format_subrecord_preview(const Subrecord& subrecord, std::size_t max_bytes = 48);

RawSubrecordMatrix build_raw_subrecord_matrix(std::span<const Record* const> records);

}  // namespace fo4
