#include "fo4/forms/definition_records.hpp"
#include "typed_record_io.hpp"

namespace fo4::forms {
namespace {

void codec_nocm(auto& io, auto& v) {
  io.editor_id(v.editor_id)
      .custom(
          v.groups,
          [](tio::Parser& p, auto& groups) {
            while (p.at("INDX")) {
              ObstacleGroup g;
              while (p.at("INDX")) {
                ObstacleEntry e;
                e.index = p.u32(p.take());
                while (p.at("DATA")) {
                  e.data.push_back(p.raw(p.take()));
                }
                e.interval = p.raw(p.require("INTV"));
                g.entries.push_back(std::move(e));
              }
              if (const auto* s = p.take_if("NAM1")) {
                g.model = p.text(*s);
              }
              groups.push_back(std::move(g));
            }
          },
          [](tio::Builder& b, const auto& groups) {
            for (const auto& g : groups) {
              for (const auto& e : g.entries) {
                b.add_u32("INDX", e.index);
                for (const auto& d : e.data) {
                  b.add("DATA", d);
                }
                b.add("INTV", e.interval);
              }
              if (g.model) {
                b.add_text("NAM1", *g.model);
              }
            }
          });
}

void codec_ovis(auto& io, auto& v) {
  io.editor_id(v.editor_id)
      .custom(
          v.objects,
          [](tio::Parser& p, auto& objs) {
            while (p.at("INDX")) {
              VisibleObject o;
              o.object = p.link(p.take());
              tio::BinIn{p, p.sized(p.require("DATA"), 24)}.floats(o.bounds);
              objs.push_back(o);
            }
          },
          [](tio::Builder& b, const auto& objs) {
            for (const auto& o : objs) {
              b.add_link("INDX", o.object);
              tio::BinOut out{b};
              out.floats(o.bounds);
              b.add("DATA", out.take());
            }
          });
}

}  // namespace

NavmeshObstacleManager decode_navmesh_obstacle_manager(const Plugin& plugin, const FormKey& key) {
  return tio::decode_record<NavmeshObstacleManager>(plugin, key, "NOCM", [](auto& io, auto& v) { codec_nocm(io, v); });
}
std::vector<Subrecord> encode_navmesh_obstacle_manager(const Plugin& plugin, const NavmeshObstacleManager& value) {
  return tio::encode_record(plugin, value, [](auto& io, auto& v) { codec_nocm(io, v); });
}
ObjectVisibilityManager decode_object_visibility_manager(const Plugin& plugin, const FormKey& key) {
  return tio::decode_record<ObjectVisibilityManager>(plugin, key, "OVIS", [](auto& io, auto& v) { codec_ovis(io, v); });
}
std::vector<Subrecord> encode_object_visibility_manager(const Plugin& plugin, const ObjectVisibilityManager& value) {
  return tio::encode_record(plugin, value, [](auto& io, auto& v) { codec_ovis(io, v); });
}

}  // namespace fo4::forms
