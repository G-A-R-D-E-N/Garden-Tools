#pragma once

#include "fo4/core/formid.hpp"
#include "fo4/core/plugin_key.hpp"
#include "fo4/plugin_core/container.hpp"

#include <cstddef>
#include <cstdint>
#include <expected>
#include <functional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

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
