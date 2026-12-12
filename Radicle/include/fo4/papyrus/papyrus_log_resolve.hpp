#pragma once

#include "fo4/papyrus/papyrus_log.hpp"

#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

namespace fo4::archive {
class AssetResolver;
}

namespace fo4::env {
class Environment;
}

namespace fo4::papyrus::log {

enum class FormStatus : std::uint8_t {
  resolved,
  created,
  outside_load_order,
  record_missing,
};

struct ResolvedForm {
  std::uint32_t raw{0};
  FormStatus status{FormStatus::outside_load_order};
  std::string form_key;
  std::string signature;
  std::string editor_id;
  std::string winner_plugin;
  bool deleted{false};
  std::size_t override_count{0};
};

enum class ScriptStatus : std::uint8_t {
  loose,
  archive,
  missing,
  invalid,
  unchecked,
};

struct ResolvedScript {
  std::string name;
  ScriptStatus status{ScriptStatus::unchecked};
  std::string archive;
  bool shadows_archive{false};
};

struct LogAnalysis {
  ParsedLog log;
  std::vector<ResolvedScript> scripts;
  std::vector<ResolvedForm> forms;
  bool scripts_checked{false};
  std::vector<std::string> warnings;
};

// Requires: the environment must be the load order of the session that wrote the log; assets may be null.
LogAnalysis analyze_papyrus_log(ParsedLog log, const env::Environment& environment, const archive::AssetResolver* assets);

}  // namespace fo4::papyrus::log
