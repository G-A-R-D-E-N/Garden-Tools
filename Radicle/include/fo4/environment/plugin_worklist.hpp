#pragma once

#include "fo4/core/signature.hpp"
#include "fo4/environment/environment.hpp"

#include <cstddef>
#include <optional>
#include <string>
#include <string_view>

namespace fo4::env {

enum class WorklistKind { all, added, overrides, winning, losing, conflicted };

// Constraint: empty text means all; matching is ASCII case-insensitive.
std::optional<WorklistKind> worklist_kind(std::string_view text);

struct WorklistOptions {
  WorklistKind kind{WorklistKind::all};
  std::optional<Signature> signature;
  // Constraint: 0 means the default of 200; anything above 5000 is clamped.
  std::size_t limit{200};
  std::size_t offset{0};
};

// Invariant: result is {Plugin, Total, Offset, Counts{Added,Overrides,Winning,Losing,Conflicted}, Rows[{FormKey,EditorID,Type,Kind,OverrideDepth,Origin,OriginLoaded,Winner,IsWinner,OverriddenBy,Plugins}]}; counts cover every record of the signature filter, Total only the rows the kind filter keeps.
// Requires: plugin_index is a valid index into env.plugins(); throws EnvironmentError otherwise.
std::string plugin_worklist_json(const Environment& env, std::size_t plugin_index, const WorklistOptions& options);

}  // namespace fo4::env
