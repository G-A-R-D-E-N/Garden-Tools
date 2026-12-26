#include "fo4/plugin/master_order.hpp"

#include <algorithm>
#include <set>
#include <utility>

#include "fo4/plugin/writer.hpp"

namespace fo4 {

MasterReorderStatus reorder_masters(Plugin& plugin, const std::vector<std::string>& order,
                                    FormLinkTypeLookup type_lookup) {
  const auto& current_masters = plugin.header.masters;
  if (order.size() != current_masters.size()) return MasterReorderStatus::wrong_count;

  std::vector<MasterDescriptor> requested;
  requested.reserve(order.size());
  std::set<PluginKey> seen;
  for (const auto& name : order) {
    if (name.empty()) return MasterReorderStatus::empty_name;
    auto key = PluginKey::from_filename(name);
    if (!seen.insert(key).second) return MasterReorderStatus::duplicate;
    const auto current = std::find_if(current_masters.begin(), current_masters.end(),
                                      [&](const auto& master) { return master.key == key; });
    if (current == current_masters.end()) return MasterReorderStatus::unknown_master;
    requested.push_back({std::move(key), current->kind});
  }
  plugin = remap_plugin_masters(std::move(plugin), std::move(requested), std::move(type_lookup));
  return MasterReorderStatus::reordered;
}

}  // namespace fo4
