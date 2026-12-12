#pragma once

#include "fo4/core/formid.hpp"
#include "fo4/environment/environment.hpp"
#include "fo4/plugin_core/container.hpp"

#include <cstddef>
#include <stdexcept>
#include <vector>

namespace fo4::patch {

class LocationRefsError : public std::runtime_error {
public:
  using std::runtime_error::runtime_error;
};

struct LocationRefsCounts {
  std::size_t locations_written{0};
  std::size_t overrides_created{0};
  std::size_t persistent{0};
  std::size_t special{0};
  std::size_t unique{0};
  std::size_t removed{0};
  std::size_t cells{0};
};

struct LocationRefsResult {
  LocationRefsCounts counts;
  std::vector<FormKey> locations;
};

// Requires: the environment lists the target's masters in load order and the target last; target is an editable copy of that last plugin.
// Constraint: only references the target places or overrides, references in cells it overrides, and every reference of a worldspace whose location (XLCN) it changes, are recomputed; the master lists (LCPR, LCUN, LCSR, LCID, LCEP) are never written, and the added and removed lists (ACPR, RCPR, ACUN, RCUN, ACSR, RCSR, ACEC, RCEC, ACID, ACEP) start from the version of each location the target overrides.
// Constraint: a reference's location is its persist location (XLCN), else its location reference when that is a location (XLRL), else its cell's location, else the location of the exterior cell at its grid, else its worldspace's location.
// Constraint: an exterior cell the target places or overrides belongs to the location its XLCN names; ACEC and RCEC hold one subrecord per worldspace with its cells sorted by grid Y, then X.
LocationRefsResult rebuild_location_refs(const env::Environment& environment, Plugin& target);

}  // namespace fo4::patch
