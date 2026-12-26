#pragma once

#include "fo4/vehicle/vehicle_model.hpp"

#include <string>
#include <vector>

namespace fo4::vehicle {

struct Pulley {
  float y{0.0f};
  float z{0.0f};
  float radius{0.0f};
  std::string wheel;
};

struct LinkPose {
  Point position{};
  float angle{0.0f};
};

struct Chain {
  std::string node;
  int count{0};
  float x{0.0f};
  bool hinged{false};
  std::vector<Pulley> pulleys;
  std::vector<LinkPose> links;
};

struct TrackWheel {
  std::string node;
  float radius{0.0f};
  std::string physics_wheel;
};

struct TankLayout {
  std::vector<TrackWheel> tracks;
  std::vector<Chain> chains;
  std::vector<Part> physics_wheels;
  float thickness{0.0f};
  float road_radius{0.0f};
};

TankLayout tank_layout(const Project& project, std::vector<std::string>& warnings);

}
