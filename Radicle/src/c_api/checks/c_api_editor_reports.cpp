#include "fo4/c_api_maintenance.h"

#include "debug_tools.hpp"
#include "editor_reports.hpp"

#include <string_view>

namespace {

using namespace radicle_c_detail;
using namespace radicle_editor_reports;

struct Method {
  std::string_view name;
  Reply (*run)(const Call&);
};

constexpr Method k_methods[] = {
    {"PatcherIniValidate", patcher_ini_validate},
    {"PatcherIniPreview", patcher_ini_preview},
    {"PatcherIniAddEntry", patcher_ini_add_entry},
    {"LootCleaningReport", loot_cleaning_report},
    {"AnalyzeLog", analyze_papyrus_log},
    {"ScriptShadows", script_shadows},
    {"PatchRulesPreview", patch_rules_preview},
    {"PatchRulesApply", patch_rules_apply},
    {"RuntimeHazards", runtime_hazards},
    {"ExplainRecord", explain_record},
    {"QuestStatus", quest_status},
    {"DebugToolVerdict", radicle_debug_tools::debug_tool_verdict},
    {"DebugToolAsset", radicle_debug_tools::debug_tool_asset},
    {"DebugToolPlugin", radicle_debug_tools::debug_tool_plugin},
    {"DebugToolEnvironment", radicle_debug_tools::debug_tool_environment},
};

}  // namespace

extern "C" {

radicle_status radicle_editor_report(const radicle_env* env, radicle_plugin* patch, const char* data_dir,
                                     const char* method, const char* args_json, uint8_t** out_bytes,
                                     size_t* out_size) {
  clear_error();
  zero_outs(out_bytes, out_size);
  return guard_exceptions("failed to build the editor report", [&]() -> radicle_status {
    if (!all_present(method, args_json, out_bytes, out_size))
      return fail(RADICLE_STATUS_INVALID_ARGUMENT, "method, args_json and outputs are required");
    const Call call{env, patch, data_dir ? utf8_path(data_dir) : std::filesystem::path{},
                    nlohmann::json::parse(args_json)};
    for (const auto& entry : k_methods) {
      if (entry.name != method) continue;
      const Reply reply = entry.run(call);
      nlohmann::json document;
      if (reply)
        document["result"] = *reply;
      else
        document["error"] = {{"code", reply.error().code}, {"message", reply.error().message}};
      return copy_out_bytes(document.dump(-1, ' ', false, nlohmann::json::error_handler_t::replace), out_bytes,
                            out_size);
    }
    return fail(RADICLE_STATUS_INVALID_ARGUMENT, "unknown editor report");
  });
}

}  // extern "C"
