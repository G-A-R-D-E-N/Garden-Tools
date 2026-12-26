#include "fo4/c_api_nif_mesh.h"

#include "c_api_nif_studio.hpp"
#include "fo4/vehicle/vehicle_cut.hpp"
#include "fo4/vehicle_mesh/cut.hpp"
#include "fo4/vehicle_mesh/fit.hpp"

#include <algorithm>
#include <array>
#include <set>

namespace {

using namespace nif_studio;
namespace vehicle = fo4::vehicle_mesh;
namespace marks = fo4::vehicle;

const json& list_of(const json& value, const char* what) {
  if (!value.is_array()) throw std::invalid_argument(std::string(what) + " must be a list");
  return value;
}

float float_of(const json& value, const char* what) {
  if (!value.is_number()) throw std::invalid_argument(std::string(what) + " must hold numbers");
  const auto number = static_cast<float>(value.get<double>());
  if (!std::isfinite(number)) throw std::invalid_argument(std::string(what) + " holds a number that is out of range");
  return number;
}

template <std::size_t N>
std::array<float, N> floats_of(const json& value, const char* what) {
  if (!value.is_array() || value.size() != N) {
    throw std::invalid_argument(std::string(what) + " needs " + std::to_string(N) + " numbers");
  }
  std::array<float, N> out{};
  for (std::size_t i = 0; i < N; ++i) out[i] = float_of(value[i], what);
  return out;
}

template <std::size_t N>
std::vector<std::array<float, N>> rows_field(const json& request, const char* key) {
  std::vector<std::array<float, N>> out;
  const auto* value = field(request, key);
  if (value == nullptr) return out;
  for (const auto& row : list_of(*value, key)) out.push_back(floats_of<N>(row, key));
  return out;
}

template <std::size_t N>
std::optional<std::array<float, N>> floats_field(const json& request, const char* key) {
  const auto* value = field(request, key);
  if (value == nullptr) return std::nullopt;
  return floats_of<N>(*value, key);
}

template <std::size_t N>
std::array<float, N> required_floats(const json& request, const char* key) {
  const auto value = floats_field<N>(request, key);
  if (!value) throw std::invalid_argument(std::string(key) + " is required");
  return *value;
}

std::optional<marks::Project> project_of(const json& request) {
  const auto* project = field(request, "project");
  if (project == nullptr) return std::nullopt;
  if (!project->is_object()) throw std::invalid_argument("project must be an object");
  return marks::read_project(project->dump());
}

vehicle::CutPlan plan_of(const json& request) {
  vehicle::CutPlan plan;
  if (const auto project = project_of(request)) {
    plan = marks::cut_plan(*project);
    plan.wheel_sides = whole_field(request, "wheel_sides").value_or(vehicle::k_default_wheel_sides);
    return plan;
  }
  plan.deleted = rows_field<6>(request, "deleted");
  plan.wheel_sides = whole_field(request, "wheel_sides").value_or(vehicle::k_default_wheel_sides);
  const auto* parts = field(request, "parts");
  if (parts == nullptr) return plan;
  for (const auto& entry : list_of(*parts, "parts")) {
    if (!entry.is_object()) throw std::invalid_argument("parts must hold objects");
    const auto* region = field(entry, "region");
    plan.parts.push_back({text_field(entry, "node"),
                          region == nullptr ? vehicle::Region{} : marks::region_of(marks::Json(*region)),
                          floats_field<3>(entry, "pivot"), floats_field<3>(entry, "fitted")});
  }
  return plan;
}

vehicle::Mesh working_mesh(const radicle_nif& nif, const json& request) {
  std::vector<std::string> warnings;
  auto mesh = vehicle::bake_mesh(nif.file, warnings);
  const auto* cut = field(request, "cut");
  if (cut == nullptr) return mesh;
  if (!cut->is_object()) throw std::invalid_argument("cut must be an object");
  return vehicle::cut_mesh(mesh, plan_of(*cut)).mesh;
}

json cut_reply(const radicle_nif& nif, const json& request) {
  std::vector<std::string> warnings;
  const auto plan = plan_of(request);
  const auto result = vehicle::cut_mesh(vehicle::bake_mesh(nif.file, warnings), plan);

  json surfaces = json::array();
  for (const auto& surface : result.mesh.surfaces) {
    surfaces.push_back({{"name", surface.name},
                        {"block", surface.block},
                        {"positions", surface.positions},
                        {"triangles", surface.triangles}});
  }
  json parts = json::array();
  for (std::size_t i = 0; i < result.parts.size(); ++i) {
    const auto& take = result.parts[i];
    parts.push_back({{"node", plan.parts[i].node},
                     {"triangles", take.triangles},
                     {"unmatched", take.unmatched},
                     {"bounds", take.bounds ? json(*take.bounds) : json(nullptr)},
                     {"pivot", take.pivot ? json(*take.pivot) : json(nullptr)}});
  }
  json reply{{"surfaces", std::move(surfaces)},
             {"owner", result.owner},
             {"source", result.source},
             {"piece", vehicle::connected_pieces(result.mesh).of_triangle},
             {"parts", std::move(parts)},
             {"warnings", warnings}};

  if (auto project = project_of(request)) {
    marks::fit_parts(*project, result, warnings);
    for (std::size_t i = 0; i < project->parts.size(); ++i) reply["parts"][i]["node"] = project->parts[i].name;
    reply["project"] = json::parse(marks::write_project(*project));
    reply["warnings"] = warnings;
  }
  if (field(request, "collision") != nullptr) {
    const auto chosen = text_list(request, "collision");
    json hulls = json::array();
    for (const auto& hull : vehicle::collision_hulls(result, chosen, 0U)) {
      json entry{{"surface", hull.surface}, {"name", hull.name}};
      if (hull.shape) {
        json vertices = json::array();
        for (const auto& v : hull.shape->vertices) {
          vertices.push_back({v[0] * fo4::nif::k_hknp_game_units_per_metre,
                              v[1] * fo4::nif::k_hknp_game_units_per_metre,
                              v[2] * fo4::nif::k_hknp_game_units_per_metre});
        }
        entry["vertices"] = std::move(vertices);
      } else {
        entry["refusal"] = hull.refusal;
      }
      hulls.push_back(std::move(entry));
    }
    reply["collision"] = std::move(hulls);
  }
  return reply;
}

vehicle::SelectMode mode_of(const json& gesture, vehicle::SelectMode fallback) {
  const auto mode = text_field(gesture, "mode");
  if (mode.empty()) return fallback;
  if (mode == "replace") return vehicle::SelectMode::replace;
  if (mode == "add") return vehicle::SelectMode::add;
  if (mode == "remove") return vehicle::SelectMode::remove;
  if (mode == "toggle") return vehicle::SelectMode::toggle;
  throw std::invalid_argument("mode must be replace, add, remove or toggle");
}

vehicle::View view_of(const json& gesture) {
  vehicle::View view;
  view.matrix = required_floats<16>(gesture, "matrix");
  view.eye = floats_field<3>(gesture, "eye");
  view.toward_eye = floats_field<3>(gesture, "toward_eye");
  return view;
}

json select_reply(const radicle_nif& nif, const json& request) {
  const auto mesh = working_mesh(nif, request);
  const auto held = vehicle::match_middles(mesh, rows_field<3>(request, "selection"));
  std::vector<std::uint32_t> triangles = held.triangles;
  std::vector<vehicle::Vec3> middles;

  const auto* gesture = field(request, "gesture");
  if (gesture != nullptr && !gesture->is_object()) throw std::invalid_argument("gesture must be an object");
  const auto kind = gesture == nullptr ? std::string{} : text_field(*gesture, "kind");
  if (kind.empty() || kind == "none") {
    middles = vehicle::middles_of(mesh, triangles);
  } else if (kind == "mirror") {
    middles = vehicle::mirrored_middles(mesh, vehicle::middles_of(mesh, triangles));
    triangles = vehicle::match_middles(mesh, middles).triangles;
  } else {
    std::vector<std::uint32_t> picked;
    auto fallback = vehicle::SelectMode::add;
    if (kind == "piece") {
      const auto at = required_whole(*gesture, "triangle");
      const auto pieces = vehicle::connected_pieces(mesh);
      if (at >= pieces.of_triangle.size()) throw std::invalid_argument("the picked triangle is not in the mesh");
      for (std::size_t t = 0; t < pieces.of_triangle.size(); ++t) {
        if (pieces.of_triangle[t] == pieces.of_triangle[at]) picked.push_back(static_cast<std::uint32_t>(t));
      }
      fallback = vehicle::SelectMode::replace;
    } else if (kind == "paint") {
      picked = whole_list(*gesture, "triangles");
      for (const auto t : picked) {
        if (t >= vehicle::triangle_count(mesh)) throw std::invalid_argument("a painted triangle is not in the mesh");
      }
    } else if (kind == "polygon") {
      picked = vehicle::triangles_in_polygon(mesh, view_of(*gesture), rows_field<2>(*gesture, "points"),
                                             flag_field(*gesture, "through"));
    } else if (kind == "box") {
      picked = vehicle::pieces_in_boxes(mesh, rows_field<6>(*gesture, "boxes"));
      fallback = vehicle::SelectMode::replace;
    } else {
      throw std::invalid_argument("unknown gesture kind " + kind);
    }
    auto mode = mode_of(*gesture, fallback);
    if (mode == vehicle::SelectMode::toggle) {
      const std::set<std::uint32_t> old(triangles.begin(), triangles.end());
      const std::set<std::uint32_t> fresh(picked.begin(), picked.end());
      mode = std::ranges::includes(old, fresh) ? vehicle::SelectMode::remove : vehicle::SelectMode::add;
    }
    middles = vehicle::middles_of(mesh, vehicle::combine_selection(triangles, picked, mode));
    if (mode == vehicle::SelectMode::remove) {
      // A triangle sharing a middle with an erased one must not keep it selected.
      const auto erased = vehicle::middles_of(mesh, picked);
      const std::set<vehicle::Vec3> gone(erased.begin(), erased.end());
      std::erase_if(middles, [&](const vehicle::Vec3& middle) { return gone.contains(middle); });
    }
    triangles = vehicle::match_middles(mesh, middles).triangles;
  }
  return {{"triangles", triangles}, {"middles", middles}, {"unmatched", held.unmatched}};
}

json fit_reply(const radicle_nif& nif, const json& request) {
  const auto kind = text_field(request, "kind");
  if (kind == "seats") {
    const auto layout = vehicle::lay_out_seats(rows_field<3>(request, "points"), number_field(request, "drop"));
    return {{"driver", layout.driver},
            {"passengers", layout.passengers},
            {"marker", layout.marker ? json(*layout.marker) : json(nullptr)}};
  }
  const auto mesh = working_mesh(nif, request);
  const auto match = vehicle::match_middles(mesh, rows_field<3>(request, "selection"));
  if (match.triangles.empty()) throw std::invalid_argument("nothing is selected");
  const auto points = vehicle::selected_points(mesh, match.triangles);
  const bool flip = flag_field(request, "flip");
  json reply;
  if (kind == "wheel") {
    const auto fit = vehicle::fit_wheel(points);
    reply = {{"centre", fit.centre}, {"radius", fit.radius}, {"width", fit.width}};
  } else if (kind == "spin") {
    const auto fit = vehicle::fit_spin(points, flip);
    reply = {{"centre", fit.centre}, {"axis", fit.axis}};
  } else if (kind == "hinge") {
    const auto fit = vehicle::fit_hinge(points, flip);
    reply = {{"pivot", fit.pivot}, {"axis", fit.axis}};
  } else if (kind == "turret_ring") {
    reply = {{"pivot", vehicle::fit_turret_ring(points)}};
  } else if (kind == "gun") {
    const auto fit = vehicle::fit_gun(points);
    reply = {{"trunnion", fit.trunnion}, {"muzzle", fit.muzzle}, {"axis", fit.axis}};
  } else if (kind == "steering_wheel") {
    const auto fit = vehicle::fit_steering_wheel(points);
    reply = {{"hub", fit.hub},
             {"axis", fit.axis},
             {"rim_radius", fit.rim_radius},
             {"tube_radius", fit.tube_radius},
             {"left_hand", fit.left_hand},
             {"right_hand", fit.right_hand}};
  } else if (kind == "delete_boxes") {
    reply = {{"boxes", vehicle::piece_boxes(mesh, match.triangles)}};
  } else {
    throw std::invalid_argument("unknown fit kind " + kind);
  }
  reply["unmatched"] = match.unmatched;
  return reply;
}

radicle_status answer(const radicle_nif* nif, const char* request_json, std::uint8_t** out_json, std::size_t* out_size,
                      json (*reply)(const radicle_nif&, const json&)) {
  radicle_c_detail::clear_error();
  zero(out_json, out_size);
  if (!nif || !out_json || !out_size) {
    return radicle_c_detail::fail(RADICLE_STATUS_INVALID_ARGUMENT, "nif and the output buffers are required");
  }
  return guarded("unknown exception while cutting a vehicle mesh",
                 [&] { return put_report(reply(*nif, parse_request(request_json)), out_json, out_size); });
}

}  // namespace

extern "C" {

radicle_status radicle_nif_vehicle_cut_json(const radicle_nif* nif, const char* request_json, uint8_t** out_json,
                                            size_t* out_size) {
  return answer(nif, request_json, out_json, out_size, cut_reply);
}

radicle_status radicle_nif_vehicle_select_json(const radicle_nif* nif, const char* request_json, uint8_t** out_json,
                                               size_t* out_size) {
  return answer(nif, request_json, out_json, out_size, select_reply);
}

radicle_status radicle_nif_vehicle_fit_json(const radicle_nif* nif, const char* request_json, uint8_t** out_json,
                                            size_t* out_size) {
  return answer(nif, request_json, out_json, out_size, fit_reply);
}

}  // extern "C"
