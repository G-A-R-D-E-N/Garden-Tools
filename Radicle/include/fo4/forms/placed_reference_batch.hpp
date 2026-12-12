#pragma once

#include "fo4/forms/cell_edit.hpp"

#include <cstddef>
#include <optional>
#include <span>
#include <string>
#include <vector>

namespace fo4::forms {

bool set_placed_reference_base(Plugin& plugin, const FormKey& reference, const FormKey& base);
bool set_placed_reference_layer(Plugin& plugin, const FormKey& reference, const std::optional<FormKey>& layer);

inline constexpr std::size_t k_batch_target_limit = 2000;

enum class BatchScope {
  references,
  cell,
  loaded,
};

struct BatchSelection {
  BatchScope scope{BatchScope::references};
  std::vector<FormKey> references;
  FormKey cell;
  std::optional<FormKey> match_base;
};

struct BatchTargets {
  std::vector<FormKey> references;
  std::size_t cells{0};
};

// Requires: BatchScope::loaded carries match_base; collecting stops one past k_batch_target_limit so callers can tell the batch is too large.
BatchTargets collect_batch_targets(const fo4::env::Environment& env, const BatchSelection& selection);

struct BatchAction {
  std::optional<FormKey> replace_base;
  std::optional<std::optional<EnableParentEdit>> enable_parent;
  std::optional<std::optional<FormKey>> layer;
  std::optional<bool> persistent;
};

struct BatchResult {
  std::size_t changed{0};
  std::vector<std::string> skipped;
};

// Requires: references.size() <= k_batch_target_limit and every FormKey named by the action already a master of the patch.
BatchResult apply_placed_batch(Plugin& patch,
                               const fo4::env::Environment& env,
                               std::span<const FormKey> references,
                               const BatchAction& action);

}  // namespace fo4::forms
