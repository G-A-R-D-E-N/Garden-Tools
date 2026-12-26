#pragma once

#include "fo4/environment/environment.hpp"
#include "fo4/core/formid.hpp"
#include "fo4/plugin_core/container.hpp"

#include <cstddef>
#include <array>
#include <cstdint>
#include <string>
#include <utility>
#include <vector>

namespace fo4::forms {

enum class CellNavigationStatus {
  updated,
  unchanged,
  cell_missing,
  not_a_cell,
  not_exterior,
  not_relocated,
  malformed,
  neighbour_missing,
  copy_failed,
  navi_unsupported,
};

struct CellNavigationResult {
  CellNavigationStatus status{CellNavigationStatus::cell_missing};
  std::size_t links_removed{0};
  std::size_t back_links_removed{0};
  std::vector<FormKey> neighbour_overrides;
  std::size_t navi_entries_updated{0};
  std::size_t navi_entries_absent{0};
  std::size_t stale_preferred_paths{0};
  std::string message;
};

CellNavigationResult relocate_cell_navigation(Plugin& patch,
                                              const env::Environment& environment,
                                              const FormKey& cell,
                                              std::int32_t old_x,
                                              std::int32_t old_y,
                                              std::int32_t new_x,
                                              std::int32_t new_y);

// Requires the navmesh to exist in the environment; copies it with its CELL/WRLD path and masters, true when it is in the plugin afterwards.
bool ensure_navmesh_override(Plugin& plugin, const env::Environment& environment, const FormKey& key);

// Invariant: every raw id is encoded in the context of the plugin that is edited; links keep the NVNM file order.
struct NavmeshInfoInput {
  FormKey navmesh;
  std::array<float, 3> location{};
  std::uint32_t crc{0};
  std::uint32_t parent_world{0};
  std::uint32_t parent{0};
  std::vector<std::uint32_t> links;
  std::vector<std::pair<std::uint32_t, std::uint32_t>> doors;
};

enum class NavmeshInfoStatus { updated, unchanged, no_navi, malformed };

// Constraint: a failed call leaves the plugin untouched. Replaces the NVMI of the navmesh in place in the NAVI override, else inserts it before NVPP.
NavmeshInfoStatus update_navmesh_info(Plugin& plugin, const env::Environment& environment, const NavmeshInfoInput& input);

bool remove_navmesh_info(Plugin& plugin, const env::Environment& environment, const FormKey& navmesh);

}  // namespace fo4::forms
