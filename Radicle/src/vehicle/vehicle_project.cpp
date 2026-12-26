#include "fo4/vehicle/vehicle_model.hpp"

#include "vehicle_json.hpp"

#include <algorithm>
#include <set>

namespace fo4::vehicle {
namespace {

using detail::number_of;
using detail::point_json;
using detail::point_of;

constexpr std::string_view k_type_names[] = {"car", "motorcycle", "truck", "boat", "plane", "helicopter", "tank"};
constexpr std::string_view k_kind_names[] = {"general",    "wheel",    "hidden_wheel", "steering_wheel", "turret",
                                             "gun",        "boat_screw", "propeller",  "rotor",          "flap",
                                             "aileron",    "elevator", "rudder",       "track_link",     "lens",
                                             "brake_lens", "lean"};

std::string_view side_of(const Part& part) {
  if (!part.pivot && !(part.box_min && part.box_max)) return "";
  const float x = part.pivot ? (*part.pivot)[0] : ((*part.box_min)[0] + (*part.box_max)[0]) * 0.5f;
  const float half = part.box_min && part.box_max ? ((*part.box_max)[0] - (*part.box_min)[0]) * 0.5f : 0.0f;
  if (std::fabs(x) <= half) return "";
  return x < 0.0f ? "L" : "R";
}

std::string base_name(const Part& part) {
  switch (part.kind) {
    case PartKind::wheel: return "Wheel";
    case PartKind::steering_wheel: return "SteeringWheel";
    case PartKind::turret: return "B21Veh_TurretAim";
    case PartKind::gun: return "C_Head";
    case PartKind::boat_screw: return "B21Veh_Propeller" + std::string(side_of(part));
    case PartKind::propeller: {
      const auto side = side_of(part);
      return side.empty() ? "Propeller" : "Prop" + std::string(side);
    }
    case PartKind::rotor: return "Rotor";
    case PartKind::flap: return "Flap";
    case PartKind::aileron: return "Aileron";
    case PartKind::elevator: return "Elevator";
    case PartKind::rudder: return "Rudder";
    case PartKind::track_link: return "Track" + std::string(side_of(part));
    case PartKind::lens: return "B21Veh_Lens";
    case PartKind::brake_lens: return "B21Veh_BrakeLens";
    case PartKind::lean: return "Lean";
    default: return "Part";
  }
}

void put(Json& out, const char* key, const std::optional<Point>& value) {
  if (value) out[key] = point_json(*value);
}

void put(Json& out, const char* key, const std::optional<float>& value) {
  if (value) out[key] = *value;
}

void take(const Json& in, const char* key, std::optional<Point>& value) {
  if (const auto found = in.find(key); found != in.end() && !found->is_null()) value = point_of(*found, key);
}

void take(const Json& in, const char* key, std::optional<float>& value) {
  if (const auto found = in.find(key); found != in.end() && !found->is_null()) value = number_of(*found, key);
}

Json part_json(const Part& part) {
  Json out{{"name", part.name}, {"kind", kind_name(part.kind)}};
  if (!part.parent.empty()) out["parent"] = part.parent;
  put(out, "pivot", part.pivot);
  put(out, "axis", part.axis);
  put(out, "muzzle", part.muzzle);
  put(out, "left_hand", part.left_hand);
  put(out, "right_hand", part.right_hand);
  put(out, "radius", part.radius);
  put(out, "width", part.width);
  put(out, "grip_radius", part.grip_radius);
  put(out, "deg", part.deg);
  put(out, "box_min", part.box_min);
  put(out, "box_max", part.box_max);
  if (part.hinged) out["hinged"] = true;
  if (!part.selection.is_null()) out["selection"] = part.selection;
  if (!part.region.is_null()) out["region"] = part.region;
  if (part.flip) out["flip"] = true;
  return out;
}

Part part_of(const Json& in) {
  Part part;
  part.name = in.value("name", std::string());
  part.kind = parse_kind(in.value("kind", std::string("general")));
  part.parent = in.value("parent", std::string());
  take(in, "pivot", part.pivot);
  take(in, "axis", part.axis);
  take(in, "muzzle", part.muzzle);
  take(in, "left_hand", part.left_hand);
  take(in, "right_hand", part.right_hand);
  take(in, "radius", part.radius);
  take(in, "width", part.width);
  take(in, "grip_radius", part.grip_radius);
  take(in, "deg", part.deg);
  take(in, "box_min", part.box_min);
  take(in, "box_max", part.box_max);
  part.hinged = in.value("hinged", false);
  if (const auto found = in.find("selection"); found != in.end()) part.selection = *found;
  if (const auto found = in.find("region"); found != in.end()) part.region = *found;
  part.flip = in.value("flip", false);
  return part;
}

Json point_list(const std::vector<Point>& points) {
  Json out = Json::array();
  for (const auto& point : points) out.push_back(point_json(point));
  return out;
}

std::vector<Point> points_of(const Json& in, const char* key) {
  std::vector<Point> out;
  if (const auto found = in.find(key); found != in.end()) {
    for (const auto& point : *found) out.push_back(point_of(point, key));
  }
  return out;
}

}

std::string_view type_name(VehicleType type) { return k_type_names[static_cast<std::size_t>(type)]; }

VehicleType parse_type(std::string_view text) {
  const auto* found = std::find(std::begin(k_type_names), std::end(k_type_names), text);
  if (found == std::end(k_type_names)) throw std::invalid_argument("unknown vehicle type: " + std::string(text));
  return static_cast<VehicleType>(found - std::begin(k_type_names));
}

std::string_view kind_name(PartKind kind) { return k_kind_names[static_cast<std::size_t>(kind)]; }

PartKind parse_kind(std::string_view text) {
  const auto* found = std::find(std::begin(k_kind_names), std::end(k_kind_names), text);
  if (found == std::end(k_kind_names)) throw std::invalid_argument("unknown part kind: " + std::string(text));
  return static_cast<PartKind>(found - std::begin(k_kind_names));
}

void name_parts(Project& project) {
  std::set<std::string> used;
  for (const auto& part : project.parts) {
    if (!part.name.empty() && !used.insert(part.name).second) {
      throw std::invalid_argument("two parts are named " + part.name);
    }
  }
  for (auto& part : project.parts) {
    if (!part.name.empty()) continue;
    const std::string base = base_name(part);
    std::string name = base;
    for (int number = 2; !used.insert(name).second; ++number) name = base + std::to_string(number);
    part.name = name;
  }
}

std::string write_project(const Project& project) {
  Json out{{"source", project.source}, {"up_axis", project.up_axis}, {"yaw", project.yaw_degrees},
           {"raise", project.raise},   {"scale", project.scale}};
  Json vehicle{{"name", project.name},
               {"id", project.id},
               {"plugin", project.plugin},
               {"form_id", project.form_id},
               {"type", type_name(project.type)},
               {"catalog_path", project.catalog_path},
               {"opened", project.opened},
               {"entry", project.entry}};
  out["vehicle"] = std::move(vehicle);
  Json parts = Json::array();
  for (const auto& part : project.parts) parts.push_back(part_json(part));
  out["parts"] = std::move(parts);
  if (!project.deleted.empty()) out["deleted"] = project.deleted;
  if (project.driver_seat) out["driver_seat"] = point_json(*project.driver_seat);
  out["passenger_seats"] = point_list(project.passenger_seats);
  put(out, "seat_drop", project.seat_drop);
  out["lamps"] = point_list(project.lamps);
  put(out, "lamp_radius", project.lamp_radius);
  put(out, "centre_offset", project.centre_offset);
  out["collision_shapes"] = project.collision_shapes;
  Json points = Json::array();
  for (const auto& point : project.mod_points) {
    Json row{{"name", point.name}, {"node", point.node},   {"model", point.model},
             {"at", point_json(point.at)}, {"scale", point.scale}, {"yaw_deg", point.yaw_degrees}};
    if (!point.extra.empty()) row["extra"] = point.extra;
    points.push_back(std::move(row));
  }
  out["mod_points"] = std::move(points);
  out["editor"] = project.editor;
  return out.dump(2);
}

Project read_project(std::string_view text) {
  const Json in = detail::parse_object(text, "the project");
  try {
    Project project;
    project.source = in.value("source", std::string());
    project.up_axis = in.value("up_axis", std::string());
    project.yaw_degrees = in.value("yaw", 0.0f);
    project.raise = in.value("raise", 0.0f);
    project.scale = in.value("scale", 1.0f);
    if (const auto found = in.find("vehicle"); found != in.end()) {
      const Json& vehicle = *found;
      project.name = vehicle.value("name", std::string());
      project.id = vehicle.value("id", std::string());
      project.plugin = vehicle.value("plugin", std::string());
      project.form_id = vehicle.value("form_id", project.form_id);
      project.type = parse_type(vehicle.value("type", std::string("car")));
      project.catalog_path = vehicle.value("catalog_path", std::string());
      project.opened = vehicle.value("opened", false);
      if (const auto entry = vehicle.find("entry"); entry != vehicle.end()) {
        if (!entry->is_object()) throw std::invalid_argument("vehicle.entry must be an object");
        project.entry = *entry;
      }
    }
    if (const auto found = in.find("parts"); found != in.end()) {
      for (const auto& part : *found) project.parts.push_back(part_of(part));
    }
    project.deleted = in.value("deleted", std::vector<std::array<float, 6>>{});
    take(in, "driver_seat", project.driver_seat);
    project.passenger_seats = points_of(in, "passenger_seats");
    take(in, "seat_drop", project.seat_drop);
    project.lamps = points_of(in, "lamps");
    take(in, "lamp_radius", project.lamp_radius);
    take(in, "centre_offset", project.centre_offset);
    project.collision_shapes = in.value("collision_shapes", std::vector<std::uint32_t>{});
    if (const auto found = in.find("mod_points"); found != in.end()) {
      for (const auto& row : *found) {
        ModPoint point;
        point.name = row.value("name", std::string());
        point.node = row.value("node", std::string());
        point.model = row.value("model", std::string());
        point.at = point_of(row.at("at"), "at");
        point.scale = row.value("scale", 1.0f);
        point.yaw_degrees = row.value("yaw_deg", 0.0f);
        if (const auto extra = row.find("extra"); extra != row.end()) point.extra = *extra;
        project.mod_points.push_back(std::move(point));
      }
    }
    if (const auto found = in.find("editor"); found != in.end()) project.editor = *found;
    return project;
  } catch (const Json::exception& error) {
    throw std::invalid_argument(std::string("the project has a value of the wrong type: ") + error.what());
  }
}

}
