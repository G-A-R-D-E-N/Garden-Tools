#pragma once

#include "fo4/diagnostics/crash_log.hpp"

#include <cstddef>
#include <cstdint>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace fo4::archive {
class AssetResolver;
}

namespace fo4::env {
class Environment;
}

namespace fo4::diagnostics {

enum class FormIdStatus : std::uint8_t {
  resolved,
  slot_not_in_log,
  plugin_not_loaded,
  record_missing,
};

struct ResolvedFormId {
  std::uint32_t raw{0};
  std::string log_plugin;
  std::uint32_t local{0};
  std::string form_key;
  FormIdStatus status{FormIdStatus::slot_not_in_log};
  bool labelled{false};
  std::string signature;
  std::string editor_id;
  std::string winner_plugin;
  bool deleted{false};
  std::size_t override_count{0};
  std::vector<std::size_t> objects;
};

enum class AssetStatus : std::uint8_t {
  resolved,
  missing,
  unchecked,
};

struct CrashAssetRef {
  std::string path;
  AssetStatus status{AssetStatus::unchecked};
  std::vector<std::size_t> objects;
};

enum class ModuleKind : std::uint8_t {
  game,
  f4se_plugin,
  system,
  graphics_wrapper,
  other,
};

struct CrashSuspectModule {
  std::string name;
  ModuleKind kind{ModuleKind::other};
  bool crash_module{false};
  std::size_t frames{0};
};

struct PluginComparison {
  std::vector<std::string> missing_now;
  std::vector<std::string> added_since;
  std::vector<std::string> reordered;
};

enum class Severity : std::uint8_t {
  info,
  low,
  medium,
  high,
};

enum class Heuristic : std::uint8_t {
  record_plugin_not_loaded,
  record_missing,
  record_deleted,
  slot_not_in_log,
  heavily_overridden,
  plugin_missing_now,
  load_order_changed,
  asset_unresolved,
  f4se_plugin_in_stack,
};

struct HeuristicInfo {
  Heuristic id;
  std::string_view key;
  Severity severity;
  std::string_view title;
  std::string_view explanation;
};

std::span<const HeuristicInfo> crash_heuristics();
const HeuristicInfo& heuristic_info(Heuristic id);

enum class Signature : std::uint8_t {
  stack_overflow,
  gpu_driver,
  audio_xaudio,
  d3d11_dxgi,
  archive_read,
  texture_streaming,
  precombines,
  plugin_limit,
  version_mismatch,
};

struct SignatureInfo {
  Signature id;
  std::string_view key;
  Severity severity;
  std::string_view title;
  std::string_view explanation;
};

std::span<const SignatureInfo> crash_signatures();
const SignatureInfo& signature_info(Signature id);

struct CrashFinding {
  std::string heuristic;
  Severity severity{Severity::info};
  std::string title;
  std::string explanation;
  std::string subject;
};

struct CrashAnalysis {
  CrashLog log;
  std::vector<ResolvedFormId> form_ids;
  std::vector<CrashAssetRef> assets;
  bool assets_checked{false};
  std::vector<CrashSuspectModule> modules;
  PluginComparison plugins;
  bool load_order_loaded{false};
  std::vector<CrashFinding> findings;
  std::vector<CrashFinding> signatures;
};

CrashAnalysis analyze_crash_log(CrashLog log, const env::Environment& environment,
                                const archive::AssetResolver* assets);

}  // namespace fo4::diagnostics
