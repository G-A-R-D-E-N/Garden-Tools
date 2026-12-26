#include "../core/c_api_env_internal.hpp"
#include "fo4/c_api_navmesh.h"
#include "fo4/forms/cell_relocate_nav.hpp"
#include "fo4/navmesh/mesh.hpp"
#include "fo4/plugin_core/reader.hpp"

#include <nlohmann/json.hpp>

#include <string_view>

namespace {

using namespace radicle_c_detail;
using namespace radicle_c_env_detail;
namespace nav = fo4::navmesh;
using Json = nlohmann::json;

std::int64_t bounded_int(const Json& value, std::int64_t high, const char* what) {
  const auto number = value.get<std::int64_t>();
  if (number < 0 || number > high) throw nav::NavmeshError(std::string(what) + " out of range");
  return number;
}

std::vector<nav::Vertex> parse_vertices(const Json& list) {
  std::vector<nav::Vertex> out;
  for (const auto& item : list) {
    if (!item.is_array() || item.size() != 3) throw nav::NavmeshError("each vertex must be [x, y, z]");
    out.push_back({item[0].get<float>(), item[1].get<float>(), item[2].get<float>()});
  }
  return out;
}

std::vector<nav::Triangle> parse_triangles(const Json& list) {
  std::vector<nav::Triangle> out;
  for (const auto& item : list) {
    const auto& v = item.at("v");
    if (!v.is_array() || v.size() != 3) throw nav::NavmeshError("each triangle needs three vertex indices");
    nav::Triangle tri;
    for (std::size_t i = 0; i < 3; ++i) {
      tri.v[i] = static_cast<std::uint16_t>(bounded_int(v[i], 0xFFFF, "triangle vertex index"));
    }
    tri.flags = item.value("flags", std::uint32_t{nav::k_flag_visited});
    tri.clearance = item.value("clearance", 0.0f);
    const auto traversal = item.value("traversal", 0.0f);
    if (!(traversal >= 0.0f && traversal <= 255.0f)) throw nav::NavmeshError("triangle traversal out of range");
    tri.traversal = static_cast<std::uint8_t>(traversal);
    out.push_back(tri);
  }
  return out;
}

std::vector<nav::CoverEdit> parse_cover_edits(const Json& params) {
  const auto& edges = params.at("edges");
  if (!edges.is_array() || edges.empty()) throw nav::NavmeshError("setCover needs a non-empty edges list");
  std::vector<nav::CoverEdit> out;
  for (const auto& item : edges) {
    nav::CoverEdit edit{static_cast<std::uint32_t>(bounded_int(item.at("triangle"), 0xFFFF, "cover edge triangle")),
                        static_cast<std::uint8_t>(bounded_int(item.at("edge"), 2, "cover edge")),
                        item.value("cover", true), std::nullopt};
    if (item.contains("data")) {
      const auto& data = item.at("data");
      if (!data.is_array() || data.size() != 4) throw nav::NavmeshError("cover data must be four bytes");
      edit.data.emplace();
      for (std::size_t i = 0; i < 4; ++i) {
        (*edit.data)[i] = static_cast<std::uint8_t>(bounded_int(data[i], 255, "cover data byte"));
      }
    }
    out.push_back(edit);
  }
  return out;
}

struct NavmeshOp {
  fo4::Plugin& plugin;
  const fo4::env::Environment& env;
  const radicle_assets* assets;
  std::string_view name;
  fo4::FormKey cell;
  fo4::FormKey navmesh;
  const Json& params;
};

const radicle_assets& required_assets(const NavmeshOp& op) {
  if (op.assets == nullptr) throw nav::NavmeshError("this navmesh operation needs the game archives");
  return *op.assets;
}

Json generate(const NavmeshOp& op) {
  const auto& assets = required_assets(op);
  nav::GenerateSettings settings;
  settings.cell_size = op.params.value("cellSize", settings.cell_size);
  settings.agent_height = op.params.value("agentHeight", settings.agent_height);
  settings.agent_radius = op.params.value("agentRadius", settings.agent_radius);
  settings.max_climb = op.params.value("maxClimb", settings.max_climb);
  settings.max_slope_degrees = op.params.value("maxSlope", settings.max_slope_degrees);
  const auto stats = nav::generate_navmesh(op.plugin, op.env, assets.value, op.cell, op.navmesh, settings);
  return {{"soupTriangles", stats.soup_triangles}, {"landTriangles", stats.land_triangles},
          {"models", stats.models}, {"modelsWithoutCollision", stats.models_without_collision},
          {"vertices", stats.vertices}, {"triangles", stats.triangles}, {"cellSize", stats.cell_size}};
}

Json finalize(const NavmeshOp& op) {
  const auto stats = nav::finalize_navmesh(op.plugin, op.env, op.cell, op.navmesh);
  auto neighbours = Json::array();
  for (const auto& key : stats.neighbours) neighbours.push_back(key.to_string());
  return {{"doorsLinked", stats.doors_linked}, {"doorsSkipped", stats.doors_skipped},
          {"borderLinks", stats.border_links}, {"neighbours", neighbours},
          {"naviEntries", stats.navi_entries}, {"naviFailed", stats.navi_failed}};
}

// Operations on an existing navmesh, after it has been overridden into the patch.
Json edit_existing(const NavmeshOp& op) {
  if (op.name == "setGeometry") {
    nav::set_geometry(op.plugin, op.navmesh, parse_vertices(op.params.at("vertices")),
                      parse_triangles(op.params.at("triangles")));
  } else if (op.name == "setCover") {
    const auto stats = nav::edit_cover_edges(op.plugin, op.navmesh, parse_cover_edits(op.params));
    return {{"added", stats.added}, {"removed", stats.removed}, {"updated", stats.updated}};
  } else if (op.name == "findCover") {
    return {{"covers", nav::find_cover_edges(op.plugin, op.navmesh)}};
  } else if (op.name == "finalize") {
    return finalize(op);
  } else if (op.name == "generate") {
    return generate(op);
  } else if (op.name == "dropToGround") {
    const auto indices = op.params.at("indices").get<std::vector<std::uint32_t>>();
    const auto moved = nav::drop_to_ground(op.plugin, op.env, required_assets(op).value, op.cell, op.navmesh,
                                           indices, op.params.value("reach", 64.0f));
    return {{"moved", moved}};
  } else {
    throw nav::NavmeshError("unknown navmesh operation");
  }
  return Json::object();
}

Json run_navmesh_op(const NavmeshOp& op) {
  if (op.name == "create") return {{"created", nav::create_navmesh_in_cell(op.plugin, op.env, op.cell).to_string()}};
  if (op.name == "delete") {
    nav::delete_navmesh(op.plugin, op.env, op.navmesh);
  } else if (op.name == "sink") {
    nav::sink_navmesh(op.plugin, op.env, op.navmesh);
  } else {
    if (!fo4::forms::ensure_navmesh_override(op.plugin, op.env, op.navmesh)) {
      throw nav::NavmeshError("navmesh not found: " + op.navmesh.to_string());
    }
    return edit_existing(op);
  }
  return Json::object();
}

}  // namespace

extern "C" {

radicle_status radicle_plugin_edit_navmesh(radicle_plugin* plugin, const radicle_env* env,
                                           const radicle_assets* assets, const char* op, radicle_form_key cell,
                                           radicle_form_key navmesh, const char* params_json, char*** out_strings,
                                           size_t* out_count) {
  clear_error();
  if (!all_present(plugin, env, op, params_json, out_strings, out_count)) {
    return fail(RADICLE_STATUS_INVALID_ARGUMENT, "plugin, env, op, params_json and the outputs are required");
  }
  zero_outs(out_strings, out_count);
  return guarded("unknown exception while editing a navmesh", [&] {
    const std::string_view name{op};
    const auto cell_key = to_form_key(cell);
    const auto navmesh_key = to_form_key(navmesh);
    const bool needs_cell = name == "create" || name == "generate" || name == "finalize" || name == "dropToGround";
    if ((needs_cell && !cell_key) || (name != "create" && !navmesh_key)) {
      return fail(RADICLE_STATUS_INVALID_ARGUMENT, "this navmesh operation needs a valid cell and navmesh key");
    }
    const auto params = Json::parse(params_json, nullptr, false);
    if (!params.is_object()) return fail(RADICLE_STATUS_INVALID_ARGUMENT, "params_json must be a JSON object");
    auto next = plugin->value;
    fo4::assign_record_form_keys(next);
    try {
      const auto result = run_navmesh_op({next, env->value, assets, name, cell_key.value_or(fo4::FormKey{}),
                                          navmesh_key.value_or(fo4::FormKey{}), params});
      const auto status = copy_strings({result.dump()}, out_strings, out_count);
      if (status == RADICLE_STATUS_OK) plugin->value = std::move(next);
      return status;
    } catch (const nav::NavmeshError& error) {
      return fail_exception(RADICLE_STATUS_INVALID_ARGUMENT, error);
    } catch (const Json::exception& error) {
      return fail_exception(RADICLE_STATUS_INVALID_ARGUMENT, error);
    }
  });
}

}
