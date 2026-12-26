#include "fo4/vehicle/vehicle_catalog.hpp"

#include "fo4/nif/havok/hknp_packfile.hpp"
#include "fo4/vehicle/vehicle_tank.hpp"
#include "vehicle_json.hpp"

#include <algorithm>
#include <cctype>
#include <charconv>
#include <cstdio>
#include <fstream>
#include <iterator>

namespace fo4::vehicle {
namespace {

using detail::array_at;
using detail::merged_row;
using detail::object_at;
using detail::point_json;
using detail::rounded;
using detail::row_with;
using detail::set_absent;

constexpr std::size_t k_max_wheels = 16;

float metres(float units) { return units / fo4::nif::k_hknp_game_units_per_metre; }

std::vector<const Part*> parts_of(const Project& project, PartKind kind) {
  std::vector<const Part*> out;
  for (const auto& part : project.parts) {
    if (part.kind == kind) out.push_back(&part);
  }
  return out;
}

const Point& pivot_of(const Part& part) {
  if (!part.pivot) throw std::invalid_argument("part " + part.name + " has no pivot");
  return *part.pivot;
}

void check_id(const std::string& id) {
  const auto allowed = [](unsigned char c) { return std::isalnum(c) != 0 || c == '_'; };
  if (id.empty() || !std::all_of(id.begin(), id.end(), allowed)) {
    throw std::invalid_argument("the vehicle ID takes letters, digits and _ only");
  }
}

void apply_structure(const Project& project, Json& entry) {
  switch (project.type) {
    case VehicleType::tank: set_absent(entry, "skid_steer", true); break;
    case VehicleType::boat: object_at(entry, "boat"); break;
    case VehicleType::plane: object_at(entry, "plane"); break;
    case VehicleType::helicopter: object_at(entry, "rotor"); break;
    default: break;
  }
}

void wheels_into(const Project& project, const std::vector<const Part*>& wheels, Json& entry,
                 std::vector<std::string>& warnings) {
  const Json before = entry.contains("wheels") ? entry["wheels"] : Json::array();
  if (!before.is_array()) throw std::invalid_argument("wheels must be an array");
  Json rows = Json::array();
  for (const auto& row : before) {
    const auto node = row.is_object() ? row.value("node", std::string()) : std::string();
    const bool marked = std::any_of(wheels.begin(), wheels.end(), [&](const Part* part) { return part->name == node; });
    if (project.opened || marked) rows.push_back(row);
  }
  float mean_y = 0.0f;
  for (const auto* wheel : wheels) mean_y += pivot_of(*wheel)[1] / static_cast<float>(wheels.size());
  const bool tank = project.type == VehicleType::tank;
  for (const auto* wheel : wheels) {
    if (row_with(rows, "node", wheel->name) != nullptr) continue;
    const Point& hub = pivot_of(*wheel);
    Json row{{"node", wheel->name}, {"axle", hub[1] > mean_y ? 0 : 1}};
    if (hub[1] <= mean_y) row["handbrake"] = true;
    else if (!tank) row["steers"] = true;
    const bool centre = wheel->kind == PartKind::wheel && wheel->width && std::fabs(hub[0]) < *wheel->width * 0.5f;
    if (centre) {
      const float offset = project.centre_offset ? *project.centre_offset : metres(*wheel->width * 0.5f);
      row["track_offset"] = rounded(-offset);
      rows.push_back(row);
      row["track_offset"] = rounded(offset);
    }
    rows.push_back(std::move(row));
    if (project.opened) warnings.push_back(wheel->name + ": check the axle of the added wheel");
  }
  if (!project.opened) {
    const auto on_axle = [&](int axle) {
      return std::any_of(rows.begin(), rows.end(), [&](const Json& row) { return row.value("axle", -1) == axle; });
    };
    if (rows.size() < 2 || !on_axle(0) || !on_axle(1)) {
      throw std::invalid_argument("the vehicle needs at least one wheel ahead and one behind");
    }
  }
  if (rows.size() > k_max_wheels) throw std::invalid_argument("a vehicle takes at most 16 wheels");
  entry["wheels"] = std::move(rows);
}

void wheel_size_into(const Project& project, const TankLayout& tank, Json& entry) {
  float radius = 0.0f;
  float width = 0.0f;
  for (const auto* wheel : parts_of(project, PartKind::wheel)) {
    radius = std::max(radius, wheel->radius.value_or(0.0f));
    width = std::max(width, wheel->width.value_or(0.0f));
  }
  if (project.type == VehicleType::tank && tank.road_radius > 0.0f) radius = tank.road_radius + tank.thickness;
  if (radius <= 0.0f && width <= 0.0f) return;
  Json& wheel = object_at(object_at(entry, "physics"), "wheel");
  if (radius > 0.0f) set_absent(wheel, "radius", rounded(metres(radius)));
  if (width > 0.0f) set_absent(wheel, "width", rounded(metres(width)));
}

void node_list_into(Json& group, const std::vector<const Part*>& parts) {
  Json& nodes = array_at(group, "nodes");
  for (const auto* part : parts) {
    if (std::find(nodes.begin(), nodes.end(), Json(part->name)) == nodes.end()) nodes.push_back(part->name);
  }
  if (parts.front()->axis) set_absent(group, "axis", point_json(*parts.front()->axis));
}

void screws_into(const std::vector<const Part*>& screws, Json& entry) {
  if (screws.empty()) return;
  Json& boat = object_at(entry, "boat");
  node_list_into(object_at(boat, "propeller_spin"), screws);
  std::vector<const Part*> sorted = screws;
  std::sort(sorted.begin(), sorted.end(),
            [](const Part* a, const Part* b) { return pivot_of(*a)[0] < pivot_of(*b)[0]; });
  Point push = pivot_of(*sorted[sorted.size() / 2]);
  if (sorted.size() % 2 == 0) {
    push = {};
    for (const auto* screw : sorted) {
      for (std::size_t axis = 0; axis < 3; ++axis) {
        push[axis] += pivot_of(*screw)[axis] / static_cast<float>(sorted.size());
      }
    }
  }
  set_absent(boat, "propeller", point_json(push));
}

void surfaces_into(const Project& project, Json& entry) {
  const std::pair<PartKind, const char*> groups[] = {
      {PartKind::flap, "flaps"}, {PartKind::aileron, "ailerons"}, {PartKind::elevator, "elevators"},
      {PartKind::rudder, "rudders"}};
  for (const auto& [kind, key] : groups) {
    const auto surfaces = parts_of(project, kind);
    if (surfaces.empty()) continue;
    const char* owner = project.type == VehicleType::boat ? "boat" : "plane";
    Json& rows = array_at(object_at(object_at(entry, owner), key), "parts");
    for (const auto* surface : surfaces) {
      Json& row = merged_row(rows, surface->name);
      if (surface->axis) set_absent(row, "axis", point_json(*surface->axis));
      if (surface->deg) set_absent(row, "deg", rounded(*surface->deg));
    }
  }
}

void turret_into(const Project& project, Json& entry) {
  const auto turrets = parts_of(project, PartKind::turret);
  const auto guns = parts_of(project, PartKind::gun);
  if (turrets.empty()) {
    if (!guns.empty()) throw std::invalid_argument("a gun needs a turret");
    return;
  }
  Json& turret = object_at(entry, "turret");
  if (guns.empty()) {
    if (!project.opened) set_absent(turret, "pitch_deg_per_s", 0);
    return;
  }
  set_absent(turret, "muzzle_node", std::string(k_muzzle_node));
  if (entry.contains("weapon")) {
    merged_row(array_at(turret, "muzzles"), std::string(k_muzzle_node));
  }
}

void steering_into(const Project& project, Json& entry) {
  const auto wheels = parts_of(project, PartKind::steering_wheel);
  if (wheels.empty()) return;
  const Part& part = *wheels.front();
  Json& steering = object_at(object_at(entry, "rider"), "steering");
  set_absent(steering, "node", part.name);
  if (part.axis) set_absent(steering, "axis", point_json(*part.axis));
  if (part.left_hand) set_absent(steering, "left_hand", point_json(*part.left_hand));
  if (part.right_hand) set_absent(steering, "right_hand", point_json(*part.right_hand));
  if (part.grip_radius) set_absent(steering, "grip_radius", rounded(*part.grip_radius));
}

void seats_into(const Project& project, Json& entry) {
  if (!project.driver_seat || project.passenger_seats.empty()) return;
  Json& seats = array_at(entry, "seats");
  if (seats.empty()) seats.push_back(Json{{"offset", Json::array({0, 0, 0})}});
  if (!seats[0].is_object()) throw std::invalid_argument("seats must hold objects");
  const Point first = seats[0].contains("offset") ? detail::point_of(seats[0]["offset"], "seats.offset") : Point{};
  for (const auto& seat : project.passenger_seats) {
    Point offset{};
    for (std::size_t axis = 0; axis < 3; ++axis) {
      offset[axis] = first[axis] + metres(seat[axis] - (*project.driver_seat)[axis]);
    }
    const Json at = point_json(offset);
    const bool held = std::any_of(seats.begin(), seats.end(), [&](const Json& row) {
      return row.is_object() && row.contains("offset") && row["offset"] == at;
    });
    if (!held) seats.push_back(Json{{"offset", at}});
  }
}

void tracks_into(const TankLayout& tank, Json& entry) {
  if (!tank.tracks.empty()) {
    Json& rows = array_at(entry, "tracks");
    for (const auto& track : tank.tracks) {
      Json& row = merged_row(rows, track.node);
      set_absent(row, "radius", rounded(track.radius));
      if (!track.physics_wheel.empty()) set_absent(row, "wheels", Json::array({track.physics_wheel}));
    }
  }
  if (tank.chains.empty()) return;
  Json& rows = array_at(entry, "chains");
  for (const auto& chain : tank.chains) {
    Json& row = merged_row(rows, chain.node);
    row["count"] = chain.count;
    row["x"] = rounded(chain.x);
    if (chain.hinged) row["hinged"] = true;
    Json pulleys = Json::array();
    for (const auto& pulley : chain.pulleys) {
      Json at = Json::array({rounded(pulley.y), rounded(pulley.z), rounded(pulley.radius)});
      if (!pulley.wheel.empty()) at.push_back(pulley.wheel);
      pulleys.push_back(std::move(at));
    }
    row["pulleys"] = std::move(pulleys);
  }
}

bool is_point_default(float value, float expected) { return std::fabs(value - expected) < 1e-4f; }

std::string read_text(const std::filesystem::path& path) {
  std::ifstream file(path, std::ios::binary);
  return {std::istreambuf_iterator<char>(file), std::istreambuf_iterator<char>()};
}

std::string lower(std::string text) {
  std::transform(text.begin(), text.end(), text.begin(),
                 [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
  return text;
}

}

std::string vehicle_key(std::string_view plugin, std::uint32_t form_id) {
  if (plugin.empty() || plugin.find('|') != std::string_view::npos) {
    throw std::invalid_argument("the plugin name is missing or has a | in it");
  }
  if (form_id == 0 || form_id > 0xFFFFFF) throw std::invalid_argument("the form id must be a 6 digit object id");
  char digits[8]{};
  std::snprintf(digits, sizeof(digits), "%06X", static_cast<unsigned>(form_id));
  return std::string(plugin) + "|" + digits;
}

Json build_entry(const Project& source, std::vector<std::string>& warnings) {
  Project project = source;
  check_id(project.id);
  name_parts(project);
  Json entry = project.entry;
  entry["editor_id"] = project.id;
  apply_structure(project, entry);

  TankLayout tank;
  if (project.type == VehicleType::tank) {
    tank = tank_layout(project, warnings);
    for (const auto& hidden : tank.physics_wheels) {
      const bool present = std::any_of(project.parts.begin(), project.parts.end(),
                                       [&](const Part& part) { return part.name == hidden.name; });
      if (!present) project.parts.push_back(hidden);
    }
  }
  std::vector<const Part*> wheels = parts_of(project, PartKind::hidden_wheel);
  if (project.type != VehicleType::tank) {
    const auto marked = parts_of(project, PartKind::wheel);
    wheels.insert(wheels.end(), marked.begin(), marked.end());
  }
  if (!wheels.empty()) {
    wheels_into(project, wheels, entry, warnings);
  } else if (!project.opened && (!entry.contains("wheels") || entry["wheels"].empty())) {
    throw std::invalid_argument("the vehicle has no wheels");
  }
  wheel_size_into(project, tank, entry);
  screws_into(parts_of(project, PartKind::boat_screw), entry);
  if (const auto propellers = parts_of(project, PartKind::propeller); !propellers.empty()) {
    node_list_into(object_at(object_at(entry, "plane"), "propeller"), propellers);
  }
  surfaces_into(project, entry);
  if (const auto rotors = parts_of(project, PartKind::rotor); !rotors.empty()) {
    Json& nodes = array_at(object_at(object_at(entry, "rotor"), "rotors"), "nodes");
    for (const auto* rotor : rotors) {
      Json& row = merged_row(nodes, rotor->name);
      if (rotor->axis) set_absent(row, "axis", point_json(*rotor->axis));
    }
  }
  turret_into(project, entry);
  steering_into(project, entry);
  seats_into(project, entry);
  tracks_into(tank, entry);
  if (!project.lamps.empty()) {
    Json lamps = Json::array();
    for (const auto& lamp : project.lamps) lamps.push_back(point_json(lamp));
    object_at(object_at(entry, "fx"), "lamps")["at"] = std::move(lamps);
  }
  if (const auto lean = parts_of(project, PartKind::lean); !lean.empty()) {
    set_absent(entry, "lean_node", lean.front()->name);
  }
  return entry;
}

std::string write_catalog(std::string_view existing, const std::string& key, const Json& entry) {
  Json document = existing.empty() ? Json{{"version", 1}} : detail::parse_object(existing, "the catalog");
  object_at(document, "vehicles")[key] = entry;
  return document.dump(2) + "\n";
}

std::vector<CatalogVehicle> read_catalog(std::string_view text) {
  const Json document = detail::parse_object(text, "the catalog");
  std::vector<CatalogVehicle> out;
  const auto vehicles = document.find("vehicles");
  if (vehicles == document.end() || !vehicles->is_object()) return out;
  for (const auto& [key, entry] : vehicles->items()) {
    if (entry.is_object()) out.push_back({key, entry});
  }
  return out;
}

std::optional<std::string> write_mounts(std::string_view existing, const std::string& key,
                                        const std::vector<ModPoint>& points) {
  if (existing.empty() && points.empty()) return std::nullopt;
  Json document = existing.empty() ? Json::object() : detail::parse_object(existing, "Mounts.json");
  Json& all = object_at(document, "points");
  if (points.empty()) {
    if (!all.contains(key)) return std::nullopt;
    all.erase(key);
  } else {
    Json rows = Json::object();
    for (const auto& point : points) {
      if (point.name.empty()) throw std::invalid_argument("a mod point has no name");
      if (rows.contains(point.name)) throw std::invalid_argument("two mod points are named " + point.name);
      Json row = point.extra.is_object() ? point.extra : Json::object();
      if (!point.node.empty()) row["node"] = point.node;
      row["at"] = point_json(point.at);
      if (!is_point_default(point.scale, 1.0f)) row["scale"] = rounded(point.scale);
      if (!is_point_default(point.yaw_degrees, 0.0f)) row["yaw_deg"] = rounded(point.yaw_degrees);
      rows[point.name] = std::move(row);
    }
    all[key] = std::move(rows);
  }
  return document.dump(2) + "\n";
}

std::vector<ModPoint> read_mounts(std::string_view text, const std::string& key) {
  std::vector<ModPoint> out;
  if (text.empty()) return out;
  Json document = detail::parse_object(text, "Mounts.json");
  const auto all = document.find("points");
  if (all == document.end() || !all->is_object() || !all->contains(key)) return out;
  for (const auto& [name, row] : (*all)[key].items()) {
    if (!row.is_object() || !row.contains("at")) continue;
    ModPoint point;
    point.name = name;
    point.extra = row;
    point.at = detail::point_of(row["at"], "at");
    if (row.contains("node")) point.node = row["node"].get<std::string>();
    if (row.contains("scale")) point.scale = detail::number_of(row["scale"], "scale");
    if (row.contains("yaw_deg")) point.yaw_degrees = detail::number_of(row["yaw_deg"], "yaw_deg");
    for (const char* handled : {"node", "at", "scale", "yaw_deg"}) point.extra.erase(handled);
    out.push_back(std::move(point));
  }
  return out;
}

Project open_vehicle(std::string_view catalog_text, const std::string& key, std::string_view mounts_text) {
  const auto vehicles = read_catalog(catalog_text);
  const auto found = std::find_if(vehicles.begin(), vehicles.end(),
                                  [&](const CatalogVehicle& vehicle) { return vehicle.key == key; });
  if (found == vehicles.end()) throw std::invalid_argument("the catalog has no vehicle " + key);
  const auto split = key.rfind('|');
  if (split == std::string::npos) throw std::invalid_argument("the vehicle key has no |: " + key);
  Project project;
  project.opened = true;
  project.plugin = key.substr(0, split);
  const char* first = key.data() + split + 1;
  const char* last = key.data() + key.size();
  const auto parsed = std::from_chars(first, last, project.form_id, 16);
  if (parsed.ec != std::errc() || parsed.ptr != last) throw std::invalid_argument("the vehicle key has no form id: " + key);
  project.entry = found->entry;
  project.id = project.entry.value("editor_id", std::string());
  project.name = project.id;
  if (project.entry.value("skid_steer", false)) project.type = VehicleType::tank;
  else if (project.entry.contains("plane")) project.type = VehicleType::plane;
  else if (project.entry.contains("rotor")) project.type = VehicleType::helicopter;
  else if (project.entry.contains("boat")) project.type = VehicleType::boat;
  else if (project.entry.contains("lean_node")) project.type = VehicleType::motorcycle;
  if (const auto fx = project.entry.find("fx"); fx != project.entry.end() && fx->is_object()) {
    if (const auto lamps = fx->find("lamps"); lamps != fx->end() && lamps->is_object() && lamps->contains("at")) {
      for (const auto& at : (*lamps)["at"]) project.lamps.push_back(detail::point_of(at, "fx.lamps.at"));
    }
  }
  project.mod_points = read_mounts(mounts_text, key);
  return project;
}

std::vector<CatalogMatch> find_vehicle_catalogs(const std::filesystem::path& nif_path) {
  std::vector<CatalogMatch> out;
  std::filesystem::path data;
  for (auto folder = nif_path.parent_path(); !folder.empty() && folder != folder.parent_path();
       folder = folder.parent_path()) {
    if (lower(folder.filename().string()) == "meshes") {
      data = folder.parent_path();
      break;
    }
  }
  if (data.empty()) return out;
  const auto catalogs = data / "F4SE" / "Plugins" / "B21_Vehicles";
  std::error_code error;
  if (!std::filesystem::is_directory(catalogs, error)) return out;
  const auto model = lower(nif_path.stem().string());
  for (const auto& file : std::filesystem::directory_iterator(catalogs, error)) {
    if (lower(file.path().extension().string()) != ".json") continue;
    const auto text = read_text(file.path());
    if (Json::parse(text, nullptr, false).is_discarded()) continue;
    const bool named = lower(file.path().stem().string()) == model;
    for (const auto& vehicle : read_catalog(text)) {
      const auto found = vehicle.entry.find("editor_id");
      const auto editor_id = found != vehicle.entry.end() && found->is_string() ? found->get<std::string>() : std::string();
      if (named || lower(editor_id) == model) out.push_back({file.path(), vehicle.key, editor_id});
    }
  }
  std::sort(out.begin(), out.end(), [](const CatalogMatch& a, const CatalogMatch& b) {
    return a.path == b.path ? a.key < b.key : a.path < b.path;
  });
  return out;
}

}
