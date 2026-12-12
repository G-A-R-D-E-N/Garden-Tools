#pragma once

#include "fo4/environment/environment.hpp"

#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace fo4::previs {

// Invariant: loses requires an existing detect rule to fire on the environment; anything unproven must be may.
enum class ImpactCertainty : std::uint8_t { loses = 0, may = 1 };

std::string_view to_string(ImpactCertainty certainty) noexcept;

struct PrevisImpactCell {
  FormKey cell;
  ImpactCertainty certainty{ImpactCertainty::may};
  std::size_t edited{0};
  // Tokens must stay stable: detect issue codes, precombined_reference_edited, land_edited, child_record_changed, shares_cluster_tome:<root>.
  std::vector<std::string> reasons;
};

// Requires an environment that already holds the plugin's pending edits; a plugin index is an index into env.plugins().
// Constraint: a date-stamp rule cannot see an unsaved edit, so membership in the cell's XCRI list is a may, never a loses.
std::vector<PrevisImpactCell> previs_impact(const env::Environment& env, std::size_t plugin,
                                            const std::optional<FormKey>& only_cell = std::nullopt);

}  // namespace fo4::previs
