#pragma once

#include <nlohmann/json.hpp>

#include <array>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace fo4::vehicle {

using Json = nlohmann::ordered_json;
using Point = std::array<float, 3>;

inline constexpr std::string_view k_muzzle_node = "B21Veh_Muzzle";

enum class VehicleType { car, motorcycle, truck, boat, plane, helicopter, tank };

enum class PartKind {
  general,
  wheel,
  hidden_wheel,
  steering_wheel,
  turret,
  gun,
  boat_screw,
  propeller,
  rotor,
  flap,
  aileron,
  elevator,
  rudder,
  track_link,
  lens,
  brake_lens,
  lean
};

struct Part {
  std::string name;
  PartKind kind{PartKind::general};
  std::string parent;
  std::optional<Point> pivot;
  std::optional<Point> axis;
  std::optional<Point> muzzle;
  std::optional<Point> left_hand;
  std::optional<Point> right_hand;
  std::optional<float> radius;
  std::optional<float> width;
  std::optional<float> grip_radius;
  std::optional<float> deg;
  std::optional<Point> box_min;
  std::optional<Point> box_max;
  bool hinged{false};
  Json selection;
  Json region;
  bool flip{false};
};

struct ModPoint {
  std::string name;
  std::string node;
  std::string model;
  Point at{};
  float scale{1.0f};
  float yaw_degrees{0.0f};
  Json extra = Json::object();
};

struct Project {
  std::string source;
  std::string up_axis;
  float yaw_degrees{0.0f};
  float raise{0.0f};
  float scale{1.0f};
  std::string name;
  std::string id;
  std::string plugin;
  std::uint32_t form_id{0x800};
  VehicleType type{VehicleType::car};
  std::string catalog_path;
  bool opened{false};
  std::vector<Part> parts;
  std::vector<std::array<float, 6>> deleted;
  std::optional<Point> driver_seat;
  std::vector<Point> passenger_seats;
  std::optional<float> seat_drop;
  std::vector<Point> lamps;
  std::optional<float> lamp_radius;
  std::optional<float> centre_offset;
  std::vector<std::uint32_t> collision_shapes;
  std::vector<ModPoint> mod_points;
  Json entry = Json::object();
  Json editor = Json::object();
};

std::string_view type_name(VehicleType type);
VehicleType parse_type(std::string_view text);
std::string_view kind_name(PartKind kind);
PartKind parse_kind(std::string_view text);

void name_parts(Project& project);

std::string write_project(const Project& project);
Project read_project(std::string_view text);

}
