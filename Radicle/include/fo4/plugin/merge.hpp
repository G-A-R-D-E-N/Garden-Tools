#pragma once

#include <cstddef>
#include <expected>
#include <filesystem>
#include <optional>
#include <set>
#include <span>
#include <string>
#include <string_view>
#include <vector>

#include "fo4/core/formid.hpp"
#include "fo4/core/plugin_key.hpp"
#include "fo4/core/signature.hpp"
#include "fo4/plugin_core/container.hpp"
#include "fo4/schema/ctda.hpp"
#include "fo4/schema/form_links.hpp"

namespace fo4 {

enum class PluginMergeStatus {
  merged,
  refused,
  invalid_input,
  master_limit_exceeded,
  id_space_exhausted,
  failed,
};

struct PluginMergeRenumber {
  FormKey from;
  FormKey to;
  Signature signature{};
};

// Invariant: an empty record key means the refusal is about the whole source plugin.
struct PluginMergeRefusal {
  PluginKey source;
  FormKey record;
  Signature signature{};
  std::string reason;
};

struct PluginMergeReport {
  PluginMergeStatus status{PluginMergeStatus::invalid_input};
  std::string message;
  std::size_t native_records_copied{0};
  std::size_t override_records_copied{0};
  std::size_t overrides_replaced{0};
  std::vector<FormKey> target_replaced;
  std::vector<PluginMergeRenumber> renumbered;
  std::vector<PluginMergeRenumber> moved;
  std::vector<PluginMergeRefusal> refused;
  std::vector<PluginKey> masters_added;
  std::vector<PluginKey> masters;
};

// Constraint: target changes only when the status is merged; sources are never modified; any refusal refuses the whole merge so no copied record can link to a record that was left behind; every report field except status, message and refused is empty unless the status is merged.
// Requires: type_lookup, when set, answers for every record in the load order; when empty the sources and the target answer.
PluginMergeReport merge_plugins(Plugin& target, std::span<const Plugin* const> sources,
                                FormLinkTypeLookup type_lookup = {});

// Invariant: one line per report.moved entry, "<old key> -> <new key> <signature>", in source load order.
std::string format_merge_form_id_map(const PluginMergeReport& report);

}  // namespace fo4

namespace fo4 {

struct ReferenceRemapEntry {
  std::size_t line{0};
  std::string from;
  std::string to;
  std::string signature;
  std::string old_editor_id;
  std::string new_editor_id;
};

struct ReferenceRemapList {
  std::vector<ReferenceRemapEntry> entries;
  std::vector<std::string> messages;
};

// Invariant: a first line with seven fields marks the xEdit CSV and is skipped as a header; otherwise each line is a from,to pair.
ReferenceRemapList parse_reference_remap_list(std::string_view text);

}  // namespace fo4

namespace fo4 {

struct StripMastersReport {
  std::vector<std::string> targets;
  std::vector<std::string> removed;
  std::vector<std::string> survivors;
  std::vector<std::string> masters_after;
  std::size_t dropped_conditions{0};
  std::size_t touched_records{0};
  bool written{false};
};

struct StripMastersError {
  std::string code;
  std::string message;
};

std::expected<StripMastersReport, StripMastersError> strip_masters_clean(
    const std::filesystem::path& source,
    const std::set<PluginKey>& strip,
    const std::optional<std::filesystem::path>& output);

}  // namespace fo4
