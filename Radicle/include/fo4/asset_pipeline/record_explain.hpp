#pragma once

#include <nlohmann/json.hpp>

#include <cstddef>
#include <expected>
#include <string>

namespace fo4::env {
class Environment;
}

namespace fo4::archive {

class AssetResolver;

struct ExplainRequest {
  // Empty, or a plugin that lacks the record, explains the winning version.
  std::string plugin;
  // "XXXXXX:Plugin.esp" or an EditorID.
  std::string record;
  int depth{1};
  std::size_t limit{2000};
};

struct ExplainFailure {
  std::string code;
  std::string message;
};

// The reply holds "record", "overrides", "rows", "truncated" and "warnings".
std::expected<nlohmann::json, ExplainFailure> explain_record(const env::Environment& env, const AssetResolver& assets,
                                                             const ExplainRequest& request);

std::expected<std::size_t, ExplainFailure> explain_subject_plugin(const env::Environment& env,
                                                                  const ExplainRequest& request);

}  // namespace fo4::archive
