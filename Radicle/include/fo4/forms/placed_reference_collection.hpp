#pragma once

#include "fo4/forms/cell_edit.hpp"

#include <array>
#include <cstddef>
#include <optional>
#include <span>
#include <string>
#include <vector>

namespace fo4::forms {

enum class CollectionKind {
  static_collection,
  pack_in,
};

struct CollectionMember {
  FormKey reference;
  FormKey base;
  std::string base_type;
  PositionRotation transform{};
  float scale{1.0f};
};

struct CollectionPlan {
  CollectionKind kind{CollectionKind::static_collection};
  FormKey cell;
  std::array<float, 3> pivot{};
  std::vector<CollectionMember> members;
  std::vector<std::string> refused;
  std::vector<std::string> skipped;
};

// Requires: references.size() <= k_batch_target_limit; refusals are returned in the plan, only a malformed request throws.
CollectionPlan plan_collection(const fo4::env::Environment& env,
                               CollectionKind kind,
                               std::span<const FormKey> references,
                               const std::optional<std::array<float, 3>>& pivot);

struct CollectionOptions {
  std::string editor_id;
  bool replace_members{false};
};

struct CollectionResult {
  FormKey record;
  std::optional<FormKey> pack_in_cell;
  std::optional<FormKey> replacement;
  std::size_t members{0};
  std::vector<std::string> skipped;
};

// Requires: the plan has no refusals and every base, the cell owner and the members' owners are already masters of the patch.
CollectionResult apply_collection(Plugin& patch,
                                  const fo4::env::Environment& env,
                                  const CollectionPlan& plan,
                                  const CollectionOptions& options);

}  // namespace fo4::forms
