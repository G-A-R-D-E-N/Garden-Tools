#pragma once

#include "fo4/core/formid.hpp"
#include "fo4/core/signature.hpp"
#include "fo4/plugin_core/container.hpp"
#include "fo4/schema/form_links.hpp"

#include <cstddef>
#include <span>
#include <string>
#include <vector>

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
