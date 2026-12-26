#pragma once

#include "../core/c_api_env_internal.hpp"

#include <nlohmann/json.hpp>

#include <cstddef>
#include <expected>
#include <filesystem>
#include <string>
#include <utility>

namespace radicle_editor_reports {

struct Failure {
  std::string code;
  std::string message;
};

using Reply = std::expected<nlohmann::json, Failure>;

struct Call {
  const radicle_env* env{nullptr};
  radicle_plugin* patch{nullptr};
  std::filesystem::path data_dir;
  nlohmann::json args;

  const nlohmann::json& arg(std::size_t index) const {
    static const nlohmann::json missing;
    return args.is_array() && index < args.size() ? args[index] : missing;
  }
  // Empty unless the argument is a string.
  std::string text(std::size_t index) const {
    const auto& value = arg(index);
    return value.is_string() ? value.get<std::string>() : std::string{};
  }
  bool has_plugins() const { return env != nullptr && !env->value.plugins().empty(); }
};

inline std::unexpected<Failure> refuse(std::string code, std::string message) {
  return std::unexpected(Failure{std::move(code), std::move(message)});
}

Reply patcher_ini_validate(const Call& call);
Reply patcher_ini_preview(const Call& call);
Reply patcher_ini_add_entry(const Call& call);
Reply loot_cleaning_report(const Call& call);
Reply analyze_papyrus_log(const Call& call);
Reply script_shadows(const Call& call);
Reply patch_rules_preview(const Call& call);
Reply patch_rules_apply(const Call& call);
Reply runtime_hazards(const Call& call);
Reply explain_record(const Call& call);
Reply quest_status(const Call& call);

}  // namespace radicle_editor_reports
