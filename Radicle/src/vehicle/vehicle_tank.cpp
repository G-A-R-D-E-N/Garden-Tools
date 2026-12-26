#include "fo4/vehicle/vehicle_tank.hpp"

#include <algorithm>
#include <cmath>
#include <limits>
#include <stdexcept>

namespace fo4::vehicle {
namespace {

constexpr float k_pi = 3.14159265358979323846f;
constexpr std::size_t k_max_road_wheels = 16;
constexpr int k_max_links = 99;
constexpr float k_road_height_in_radii = 0.25f;

struct Run {
  float from_y, from_z, to_y, to_z, normal_y, normal_z, straight, turn;
};

std::array<float, 2> belt_normal(const Pulley& a, const Pulley& b) {
  const float dy = b.y - a.y;
  const float dz = b.z - a.z;
  const float length = std::hypot(dy, dz);
  if (length <= std::fabs(a.radius - b.radius)) throw std::invalid_argument("two track wheels overlap");
  const float along = (a.radius - b.radius) / length;
  const float across = std::sqrt(1.0f - along * along);
  return {along * dy / length - across * dz / length, along * dz / length + across * dy / length};
}

std::vector<Run> runs_round(const std::vector<Pulley>& wheels) {
  const std::size_t count = wheels.size();
  std::vector<Run> runs(count);
  for (std::size_t i = 0; i < count; ++i) {
    const Pulley& before = wheels[(i + count - 1) % count];
    const Pulley& here = wheels[i];
    const auto normal = belt_normal(before, here);
    const auto next = belt_normal(here, wheels[(i + 1) % count]);
    float turn = std::atan2(normal[1], normal[0]) - std::atan2(next[1], next[0]);
    turn -= 2.0f * k_pi * std::floor((turn + k_pi / 2.0f) / (2.0f * k_pi));
    Run& run = runs[i];
    run.from_y = before.y + before.radius * normal[0];
    run.from_z = before.z + before.radius * normal[1];
    run.to_y = here.y + here.radius * normal[0];
    run.to_z = here.z + here.radius * normal[1];
    run.normal_y = normal[0];
    run.normal_z = normal[1];
    run.straight = std::hypot(run.to_y - run.from_y, run.to_z - run.from_z);
    run.turn = std::max(0.0f, turn);
  }
  return runs;
}

LinkPose pose_at(const std::vector<Pulley>& wheels, const std::vector<Run>& runs, float distance, float x) {
  float y = 0.0f;
  float z = 0.0f;
  float along_y = 1.0f;
  float along_z = 0.0f;
  for (std::size_t i = 0; i < runs.size(); ++i) {
    const Run& run = runs[i];
    const Pulley& wheel = wheels[i];
    if (distance < run.straight) {
      along_y = (run.to_y - run.from_y) / run.straight;
      along_z = (run.to_z - run.from_z) / run.straight;
      y = run.from_y + along_y * distance;
      z = run.from_z + along_z * distance;
      break;
    }
    distance -= run.straight;
    const float arc = wheel.radius * run.turn;
    if (distance < arc || i + 1 == runs.size()) {
      const float angle = std::atan2(run.normal_z, run.normal_y) - std::min(distance / wheel.radius, run.turn);
      y = wheel.y + wheel.radius * std::cos(angle);
      z = wheel.z + wheel.radius * std::sin(angle);
      along_y = std::sin(angle);
      along_z = -std::cos(angle);
      break;
    }
    distance -= arc;
  }
  return {{x, y, z}, std::atan2(-along_z, -along_y)};
}

bool same_side(float wheel_x, const Part& link) {
  const float half = ((*link.box_max)[0] - (*link.box_min)[0]) * 0.5f;
  const float x = (*link.pivot)[0];
  return std::fabs(x) <= half || (x < 0.0f) == (wheel_x < 0.0f);
}

}

TankLayout tank_layout(const Project& project, std::vector<std::string>& warnings) {
  TankLayout layout;
  std::vector<const Part*> wheels;
  std::vector<const Part*> links;
  for (const auto& part : project.parts) {
    if (part.kind == PartKind::wheel) {
      if (!part.pivot || !part.radius || *part.radius <= 0.0f) {
        throw std::invalid_argument("track wheel " + part.name + " needs a hub and a radius");
      }
      wheels.push_back(&part);
    } else if (part.kind == PartKind::track_link) {
      if (!part.pivot || !part.box_min || !part.box_max) {
        throw std::invalid_argument("track link " + part.name + " has no measured box");
      }
      links.push_back(&part);
    }
  }
  if (wheels.empty()) return layout;

  float lowest = std::numeric_limits<float>::max();
  for (const auto* wheel : wheels) lowest = std::min(lowest, (*wheel->pivot)[2] - *wheel->radius);
  std::vector<const Part*> road;
  std::vector<const Part*> ends;
  for (const auto* wheel : wheels) {
    const bool low = (*wheel->pivot)[2] - *wheel->radius - lowest <= *wheel->radius * k_road_height_in_radii;
    (low ? road : ends).push_back(wheel);
  }
  if (road.size() > k_max_road_wheels) throw std::invalid_argument("a tank takes at most 16 road wheels");
  float mean_y = 0.0f;
  for (const auto* wheel : road) mean_y += (*wheel->pivot)[1] / static_cast<float>(road.size());
  const auto ahead = [mean_y](const Part* wheel) { return (*wheel->pivot)[1] > mean_y; };
  if (std::none_of(road.begin(), road.end(), ahead) || std::all_of(road.begin(), road.end(), ahead)) {
    throw std::invalid_argument("a tank needs road wheels ahead of and behind their middle");
  }

  for (const auto* link : links) {
    layout.thickness = std::max(layout.thickness, (*link->box_max)[2] - (*link->box_min)[2]);
  }
  const float lift = layout.thickness * 0.5f;

  for (const auto* wheel : road) {
    Part hidden;
    hidden.name = "Track" + wheel->name;
    hidden.kind = PartKind::hidden_wheel;
    hidden.pivot = wheel->pivot;
    layout.road_radius = std::max(layout.road_radius, *wheel->radius);
    layout.tracks.push_back({wheel->name, *wheel->radius, hidden.name});
    layout.physics_wheels.push_back(std::move(hidden));
  }
  for (const auto* wheel : ends) layout.tracks.push_back({wheel->name, *wheel->radius + lift, {}});

  for (const auto* link : links) {
    Chain chain;
    chain.node = link->name;
    chain.x = (*link->pivot)[0];
    chain.hinged = link->hinged;
    const auto pulley = [&](const Part* wheel, std::string physics) {
      return Pulley{(*wheel->pivot)[1], (*wheel->pivot)[2], *wheel->radius + lift, std::move(physics)};
    };
    std::vector<Pulley> bottom;
    for (const auto* wheel : road) {
      if (same_side((*wheel->pivot)[0], *link)) bottom.push_back(pulley(wheel, "Track" + wheel->name));
    }
    std::sort(bottom.begin(), bottom.end(), [](const Pulley& a, const Pulley& b) { return a.y > b.y; });
    if (bottom.empty()) {
      warnings.push_back(chain.node + ": no road wheel on its side, so it gets no chain");
      continue;
    }
    const Part* front = nullptr;
    const Part* rear = nullptr;
    for (const auto* wheel : ends) {
      if (!same_side((*wheel->pivot)[0], *link)) continue;
      const float y = (*wheel->pivot)[1];
      if (y > bottom.front().y && (front == nullptr || y > (*front->pivot)[1])) front = wheel;
      if (y < bottom.back().y && (rear == nullptr || y < (*rear->pivot)[1])) rear = wheel;
    }
    if (front != nullptr) chain.pulleys.push_back(pulley(front, {}));
    chain.pulleys.insert(chain.pulleys.end(), bottom.begin(), bottom.end());
    if (rear != nullptr) chain.pulleys.push_back(pulley(rear, {}));
    if (chain.pulleys.size() < 2 || chain.pulleys.front().y <= chain.pulleys.back().y) {
      warnings.push_back(chain.node + ": the track needs two wheels one ahead of the other");
      continue;
    }
    const auto runs = runs_round(chain.pulleys);
    float loop = 0.0f;
    for (std::size_t i = 0; i < runs.size(); ++i) loop += runs[i].straight + chain.pulleys[i].radius * runs[i].turn;
    const float length = (*link->box_max)[1] - (*link->box_min)[1];
    if (length <= 0.0f) throw std::invalid_argument("track link " + link->name + " has no length");
    const float fitted = std::round(loop / length);
    chain.count = static_cast<int>(std::clamp(fitted, 1.0f, static_cast<float>(k_max_links)));
    if (fitted > static_cast<float>(k_max_links)) {
      warnings.push_back(chain.node + ": the loop wants more than 99 links, so they are spread out");
    }
    for (int k = 0; k < chain.count; ++k) {
      chain.links.push_back(pose_at(chain.pulleys, runs, loop * static_cast<float>(k) / static_cast<float>(chain.count), chain.x));
    }
    layout.chains.push_back(std::move(chain));
  }
  return layout;
}

}
