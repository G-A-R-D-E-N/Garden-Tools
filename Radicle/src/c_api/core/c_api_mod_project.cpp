#include "fo4/c_api_archive_ops.h"

#include "c_api_env_internal.hpp"
#include "c_api_json_reply.hpp"

#include "fo4/patch/mod_override.hpp"
#include "fo4/plugin/mod_project.hpp"

#include <nlohmann/json.hpp>

#include <array>
#include <stdexcept>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace {

using namespace radicle_c_detail;
using nlohmann::json;

using ModProjectCall = fo4::mod::ModProjectReport (*)(const fo4::mod::ModProjectRequest&);

constexpr std::array<std::pair<std::string_view, ModProjectCall>, 8> k_mod_actions{{
    {"create", &fo4::mod::create_mod_project},
    {"describe", &fo4::mod::describe_mod_project},
    {"build", &fo4::mod::build_mod_project},
    {"scripts", &fo4::mod::prepare_mod_scripts},
    {"pack", &fo4::mod::pack_mod_project},
    {"deploy", &fo4::mod::deploy_mod_project},
    {"undeploy", &fo4::mod::undeploy_mod_project},
    {"override", &fo4::patch::add_mod_override},
}};

ModProjectCall mod_action(const std::string& name) {
  for (const auto& [action, call] : k_mod_actions) {
    if (action == name) return call;
  }
  throw std::invalid_argument("unknown mod project action: " + name);
}

fo4::mod::ModProjectRequest mod_request(const json& document) {
  fo4::mod::ModProjectRequest request;
  request.root = utf8_path(document.value("root", std::string{}));
  request.dry_run = document.value("dryRun", false);
  request.overwrite = document.value("overwrite", false);
  request.loose = document.value("loose", false);
  request.name = document.value("name", std::string{});
  request.plugin = document.value("plugin", std::string{});
  request.masters = document.value("masters", std::vector<std::string>{});
  request.target = utf8_path(document.value("target", std::string{}));
  request.enable = document.value("enable", false);
  request.plugins_list = utf8_path(document.value("pluginsList", std::string{}));
  request.from = utf8_path(document.value("from", std::string{}));
  request.record = document.value("record", std::string{});
  request.language = document.value("language", request.language);
  for (const auto& root : document.value("assetRoots", std::vector<std::string>{})) {
    request.asset_roots.push_back(utf8_path(root));
  }
  for (const auto& archive : document.value("archives", std::vector<std::string>{})) {
    request.archives.push_back(utf8_path(archive));
  }
  return request;
}

json mod_report(const fo4::mod::ModProjectReport& report) {
  json actions = json::array();
  for (const auto& action : report.actions) {
    actions.push_back({{"op", action.op}, {"path", action.path}, {"detail", action.detail}});
  }
  return {{"name", report.name},
          {"plugin", report.plugin},
          {"dryRun", report.dry_run},
          {"sources", report.sources},
          {"scripts", report.scripts},
          {"scriptSourceDir", report.script_source_dir},
          {"scriptOutputDir", report.script_output_dir},
          {"deployedTo", report.deployed_to},
          {"pluginsList", report.plugins_list},
          {"actions", std::move(actions)},
          {"notes", report.notes}};
}

}  // namespace

extern "C" {

radicle_status radicle_mod_project_run(const char* request_json, uint8_t** out_json, size_t* out_size) {
  clear_error();
  if (out_json != nullptr) *out_json = nullptr;
  if (out_size != nullptr) *out_size = 0;
  if (request_json == nullptr || out_json == nullptr || out_size == nullptr) {
    return fail(RADICLE_STATUS_INVALID_ARGUMENT, "request_json, out_json and out_size are required");
  }
  return guard_io_exceptions("unknown exception while running a mod project action", [&]() -> radicle_status {
    try {
      const auto document = json::parse(request_json);
      const auto call = mod_action(document.value("action", std::string{}));
      return copy_json(mod_report(call(mod_request(document))), out_json, out_size);
    } catch (const json::exception& error) {
      return fail_exception(RADICLE_STATUS_INVALID_ARGUMENT, error);
    }
  });
}

}  // extern "C"
