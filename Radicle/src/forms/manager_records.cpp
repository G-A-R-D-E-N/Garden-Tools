#include "fo4/forms/manager_records.hpp"

#include "typed_record_io.hpp"

namespace fo4::forms {

NavmeshObstacleManager decode_navmesh_obstacle_manager(const Plugin& plugin, const FormKey& key) {
  tio::Parser p{plugin, tio::require_record(plugin, key), "NOCM"};
  NavmeshObstacleManager out;
  out.editor_id = p.editor_id();
  while (p.at("INDX")) {
    ObstacleGroup group;
    while (p.at("INDX")) {
      ObstacleEntry entry;
      entry.index = p.u32(p.take());
      while (p.at("DATA")) entry.data.push_back(p.raw(p.take()));
      entry.interval = p.raw(p.require("INTV"));
      group.entries.push_back(std::move(entry));
    }
    if (const auto* sub = p.take_if("NAM1")) group.model = p.text(*sub);
    out.groups.push_back(std::move(group));
  }
  p.finish();
  return out;
}

std::vector<Subrecord> encode_navmesh_obstacle_manager(const Plugin& plugin, const NavmeshObstacleManager& value) {
  tio::Builder b{plugin};
  b.add_editor_id(value.editor_id);
  for (const auto& group : value.groups) {
    for (const auto& entry : group.entries) {
      b.add_u32("INDX", entry.index);
      for (const auto& data : entry.data) b.add("DATA", data);
      b.add("INTV", entry.interval);
    }
    if (group.model) b.add_text("NAM1", *group.model);
  }
  return b.take();
}

ObjectVisibilityManager decode_object_visibility_manager(const Plugin& plugin, const FormKey& key) {
  tio::Parser p{plugin, tio::require_record(plugin, key), "OVIS"};
  ObjectVisibilityManager out;
  out.editor_id = p.editor_id();
  while (p.at("INDX")) {
    VisibleObject object;
    object.object = p.link(p.take());
    const auto data = p.sized(p.require("DATA"), 24);
    for (std::size_t i = 0; i < object.bounds.size(); ++i) {
      object.bounds[i] = fo4::binary::checked::read_f32(data, i * 4);
    }
    out.objects.push_back(object);
  }
  p.finish();
  return out;
}

std::vector<Subrecord> encode_object_visibility_manager(const Plugin& plugin, const ObjectVisibilityManager& value) {
  tio::Builder b{plugin};
  b.add_editor_id(value.editor_id);
  for (const auto& object : value.objects) {
    b.add_link("INDX", object.object);
    tio::Out out;
    for (const auto bound : object.bounds) out.f32(bound);
    b.add("DATA", out.take());
  }
  return b.take();
}

}  // namespace fo4::forms
