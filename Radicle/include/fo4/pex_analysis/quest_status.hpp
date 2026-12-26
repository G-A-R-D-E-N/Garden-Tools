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
}

namespace fo4::quest {

struct QuestStatusRequest {
  std::size_t plugin{0};
  // Empty for every quest in the plugin, else "XXXXXX:Plugin.esp" or an EditorID.
  std::string quest;
};

struct QuestStatusFailure {
  std::string code;
  std::string message;
};

// The reply holds "plugin", "rows" (one quest each) and "warnings".
std::expected<nlohmann::json, QuestStatusFailure> quest_status(const env::Environment& env,
                                                               const archive::AssetResolver& assets,
                                                               const QuestStatusRequest& request);

}  // namespace fo4::quest
