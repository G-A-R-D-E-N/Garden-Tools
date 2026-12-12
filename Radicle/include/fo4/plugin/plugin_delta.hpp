#pragma once

#include "fo4/plugin_core/container.hpp"

#include <cstddef>

namespace fo4 {

struct PluginDeltaResult {
  Plugin plugin;
  std::size_t kept{0};
  std::size_t removed_identical{0};
  std::size_t deleted_added{0};
  std::size_t skipped_nested_deleted{0};
};

struct PluginDeltaOptions {
  bool add_deleted{true};
  bool require_same_masters{true};
};

// Requires: with require_same_masters both plugins list the same masters in the same order, otherwise it throws std::invalid_argument.
PluginDeltaResult create_plugin_delta(const Plugin& older, const Plugin& newer,
                                      const PluginDeltaOptions& options = {});

}  // namespace fo4
