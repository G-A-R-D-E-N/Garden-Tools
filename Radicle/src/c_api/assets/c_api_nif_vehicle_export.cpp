#include "fo4/c_api_nif.h"

#include "c_api_nif_studio.hpp"
#include "fo4/core/flags.hpp"
#include "fo4/plugin/writer.hpp"
#include "fo4/plugin_core/reader.hpp"
#include "fo4/vehicle/vehicle_catalog.hpp"
#include "fo4/vehicle/vehicle_cut.hpp"
#include "fo4/vehicle/vehicle_export.hpp"
#include "fo4/vehicle/vehicle_plugin.hpp"

#include <algorithm>
#include <cctype>
#include <fstream>
#include <iterator>
#include <span>

namespace {

using namespace nif_studio;
namespace vehicle = fo4::vehicle;

vehicle::Project project_of(const json& request) {
  const auto* project = field(request, "project");
  if (project == nullptr || !project->is_object()) throw std::invalid_argument("project must be an object");
  return vehicle::read_project(project->dump());
}

json project_json(const vehicle::Project& project) { return json::parse(vehicle::write_project(project)); }

std::vector<vehicle::ShapeAssignment> assignments_of(const json& request) {
  std::vector<vehicle::ShapeAssignment> out;
  const auto* list = field(request, "assignments");
  if (list == nullptr) return out;
  if (!list->is_array()) throw std::invalid_argument("assignments must be a list");
  for (const auto& entry : *list) {
    if (!entry.is_object()) throw std::invalid_argument("assignments must hold objects");
    const auto* triangles = field(entry, "triangles");
    if (triangles == nullptr || !triangles->is_array()) throw std::invalid_argument("triangles must be a list");
    out.push_back({required_whole(entry, "shape"), triangles->get<std::vector<std::int32_t>>()});
  }
  return out;
}

radicle_status export_reply(const radicle_nif& nif, const json& request, radicle_nif_report_output* out) {
  const auto project = project_of(request);
  const auto assignments = assignments_of(request);
  const bool marked = field(request, "assignments") == nullptr;
  std::vector<std::byte> bytes;
  json report{{"ok", true}};
  if (flag_field(request, "fbx")) {
    auto result = marked ? vehicle::export_marked_fbx(nif.file, project)
                         : vehicle::export_vehicle_fbx(nif.file, project, assignments);
    bytes = std::move(result.bytes);
    report["warnings"] = result.warnings;
  } else {
    auto model = marked ? vehicle::export_marked_nif(nif.file, project)
                        : vehicle::export_vehicle_nif(nif.file, project, assignments);
    bytes = std::move(model.bytes);
    report["warnings"] = model.warnings;
    report["project"] = project_json(model.project);
    report["nodes"] = model.nodes;
  }
  radicle_nif_report_output made{};
  auto status = radicle_c_detail::copy_out_bytes(std::span<const std::byte>(bytes), &made.bytes, &made.size,
                                                 k_bytes_messages);
  if (status == RADICLE_STATUS_OK) status = put_report(report, &made.report, &made.report_size);
  if (status != RADICLE_STATUS_OK) {
    radicle_free_bytes(made.bytes);
    return status;
  }
  *out = made;
  return status;
}

json save_reply(const json& request) {
  const auto project = project_of(request);
  std::vector<std::string> warnings;
  const auto key = vehicle::vehicle_key(project.plugin, project.form_id);
  const auto entry = vehicle::build_entry(project, warnings);
  const auto mounts = vehicle::write_mounts(text_field(request, "mounts"), key, project.mod_points);
  return {{"key", key},
          {"catalog", vehicle::write_catalog(text_field(request, "catalog"), key, entry)},
          {"mounts", mounts ? json(*mounts) : json(nullptr)},
          {"warnings", warnings}};
}

json open_reply(const json& request) {
  if (const auto nif_path = path_field(request, "nif_path"); !nif_path.empty()) {
    json matches = json::array();
    for (const auto& match : vehicle::find_vehicle_catalogs(nif_path)) {
      const auto path = match.path.u8string();
      matches.push_back({{"path", std::string(path.begin(), path.end())},
                         {"key", match.key},
                         {"editor_id", match.editor_id}});
    }
    return {{"matches", std::move(matches)}};
  }
  return {{"project", project_json(vehicle::open_vehicle(text_field(request, "catalog"), text_field(request, "key"),
                                                         text_field(request, "mounts")))}};
}

fo4::Plugin destination_of(const std::filesystem::path& path) {
  if (std::filesystem::exists(path)) return fo4::read_plugin_file(path);
  const auto name = path.filename().u8string();
  auto plugin = fo4::make_empty_plugin(std::string(name.begin(), name.end()));
  auto extension = path.extension().string();
  std::transform(extension.begin(), extension.end(), extension.begin(),
                 [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
  if (extension == ".esp") {
    plugin.header.tes4_flags = fo4::RecordFlags{fo4::RecordFlags::small_file};
    plugin.tes4.header.flags = plugin.header.tes4_flags;
  } else if (extension != ".esl") {
    throw std::invalid_argument("the plugin must be an .esp or .esl");
  }
  return plugin;
}

json plugin_reply(const json& request) {
  const auto project = project_of(request);
  const auto nif_path = path_field(request, "nif");
  const auto chairs_path = path_field(request, "chairs");
  const auto plugin_path = path_field(request, "plugin");
  if (nif_path.empty() || chairs_path.empty() || plugin_path.empty()) {
    throw std::invalid_argument("nif, chairs and plugin paths are required");
  }
  std::ifstream in(nif_path, std::ios::binary);
  if (!in) throw std::invalid_argument("the vehicle model cannot be read");
  const std::string model((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
  const auto chairs = fo4::read_plugin_file(chairs_path);
  auto destination = destination_of(plugin_path);
  const auto key = vehicle::write_vehicle_furniture(destination, chairs, text_field(request, "chair"), project,
                                                    std::as_bytes(std::span(model.data(), model.size())));
  fo4::write_plugin_file(destination, plugin_path);
  return {{"form_id", key.local().value()}, {"record", key.to_string()}};
}

radicle_status answer(const char* request_json, std::uint8_t** out_json, std::size_t* out_size,
                      json (*reply)(const json&)) {
  radicle_c_detail::clear_error();
  zero(out_json, out_size);
  if (!request_json || !out_json || !out_size) {
    return radicle_c_detail::fail(RADICLE_STATUS_INVALID_ARGUMENT, "the request and the output buffers are required");
  }
  return guarded("unknown exception while saving a vehicle",
                 [&] { return put_report(reply(parse_request(request_json)), out_json, out_size); });
}

}

extern "C" {

radicle_status radicle_nif_vehicle_export(const radicle_nif* nif, const char* request_json,
                                          radicle_nif_report_output* out) {
  radicle_c_detail::clear_error();
  if (out) *out = {};
  if (!nif || !request_json || !out) {
    return radicle_c_detail::fail(RADICLE_STATUS_INVALID_ARGUMENT, "nif, request and out are required");
  }
  return guarded("unknown exception while exporting a vehicle",
                 [&] { return export_reply(*nif, parse_request(request_json), out); });
}

radicle_status radicle_vehicle_save_json(const char* request_json, uint8_t** out_json, size_t* out_size) {
  return answer(request_json, out_json, out_size, save_reply);
}

radicle_status radicle_vehicle_open_json(const char* request_json, uint8_t** out_json, size_t* out_size) {
  return answer(request_json, out_json, out_size, open_reply);
}

radicle_status radicle_vehicle_plugin_json(const char* request_json, uint8_t** out_json, size_t* out_size) {
  return answer(request_json, out_json, out_size, plugin_reply);
}

}
