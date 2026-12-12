#pragma once

#include "fo4/forms/typed_record_common.hpp"

#include <array>
#include <vector>

namespace fo4::forms {

struct ObstacleEntry {
  std::uint32_t index{0};
  std::vector<RawBytes> data;
  RawBytes interval;

  friend bool operator==(const ObstacleEntry&, const ObstacleEntry&) = default;
};

struct ObstacleGroup {
  std::vector<ObstacleEntry> entries;
  std::optional<std::string> model;

  friend bool operator==(const ObstacleGroup&, const ObstacleGroup&) = default;
};

struct NavmeshObstacleManager {
  std::string editor_id;
  std::vector<ObstacleGroup> groups;
};

struct VisibleObject {
  FormKey object;
  std::array<float, 6> bounds{};
};

struct ObjectVisibilityManager {
  std::string editor_id;
  std::vector<VisibleObject> objects;
};

NavmeshObstacleManager decode_navmesh_obstacle_manager(const Plugin& plugin, const FormKey& key);
std::vector<Subrecord> encode_navmesh_obstacle_manager(const Plugin& plugin, const NavmeshObstacleManager& value);

ObjectVisibilityManager decode_object_visibility_manager(const Plugin& plugin, const FormKey& key);
std::vector<Subrecord> encode_object_visibility_manager(const Plugin& plugin, const ObjectVisibilityManager& value);

}  // namespace fo4::forms
