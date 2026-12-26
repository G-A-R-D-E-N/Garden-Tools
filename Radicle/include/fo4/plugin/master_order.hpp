#pragma once

#include <string>
#include <vector>

#include "fo4/plugin_core/container.hpp"
#include "fo4/schema/form_links.hpp"

namespace fo4 {

enum class MasterReorderStatus {
  reordered,
  wrong_count,
  empty_name,
  duplicate,
  unknown_master,
};

// Invariant: the plugin changes only when the status is reordered; the new order must hold every existing master exactly once, and each master keeps its plugin kind; a throw leaves the plugin unspecified, so callers work on a copy.
MasterReorderStatus reorder_masters(Plugin& plugin, const std::vector<std::string>& order,
                                    FormLinkTypeLookup type_lookup = {});

}  // namespace fo4
