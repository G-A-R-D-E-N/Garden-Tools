#pragma once

#include "fo4/archive/assets.hpp"

#include <cstddef>
#include <cstdint>
#include <functional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace fo4::nif {

enum class HealthSeverity : std::uint8_t { info, warning, error };

std::string_view health_severity_name(HealthSeverity severity) noexcept;

// Invariant: a limit of 0 means no limit is set and raises no row; the defaults are the commonly quoted figures for full and light plugins, and the archive limit has no default because it is disputed.
struct LoadOrderLimits {
  std::size_t full_plugins{254};
  std::size_t light_plugins{4096};
  std::size_t ba2_archives{0};
};

// Requires: plugins are passed in load order; asset_paths are the record asset paths of that plugin.
struct HealthPluginInput {
  std::string name;
  bool light{false};
  std::vector<std::string> masters;
  std::vector<std::string> asset_paths;
};

// Invariant: returns an empty string for a healthy texture and a failure text otherwise; an empty probe selects the built-in header and size check, so a fuller DDS scan plugs in here.
using DdsProbe = std::function<std::string(std::string_view path, std::span<const std::byte> bytes)>;

// Invariant: a per-plugin check limit of 0 checks every model, material and texture; models and materials share the model limit, and textures named inside them count against the texture limit.
struct HealthOptions {
  LoadOrderLimits limits;
  std::size_t max_examples{10};
  std::size_t max_nifs_per_plugin{500};
  std::size_t max_dds_per_plugin{500};
  DdsProbe dds_probe;
  // Constraint: called from the report thread before each plugin and once at the end with (plugins, plugins).
  std::function<void(std::size_t done, std::size_t total)> progress;
};

struct HealthRow {
  HealthSeverity severity{HealthSeverity::info};
  std::string code;
  std::string plugin;
  std::string message;
  std::size_t count{1};
  std::vector<std::string> examples;
};

struct LoadOrderCounts {
  std::size_t full_plugins{0};
  std::size_t light_plugins{0};
  std::size_t ba2_archives{0};
};

// Invariant: rows are sorted errors first, then warnings, then info; within a severity by load position of the plugin (load-order-wide rows first), then by code.
struct LoadOrderHealthReport {
  LoadOrderCounts counts;
  LoadOrderLimits limits;
  std::vector<HealthRow> rows;
  std::size_t errors{0};
  std::size_t warnings{0};
  std::size_t infos{0};
};

LoadOrderHealthReport build_load_order_report(std::span<const HealthPluginInput> plugins,
                                              const archive::AssetResolver& resolver,
                                              const HealthOptions& options = {});

}  // namespace fo4::nif
