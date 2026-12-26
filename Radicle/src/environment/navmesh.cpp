#include "fo4/environment/navmesh.hpp"
#include "record_reader.hpp"
#include "fo4/binary/cursor.hpp"
#include "fo4/schema/form_link_mixed.hpp"
#include "fo4/environment/navmesh_rules.hpp"
#include "fo4/environment/placed.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <exception>
#include <limits>
#include <map>
#include <memory>
#include <queue>
#include <tuple>

namespace fo4::env {
namespace {

using binary::Cursor;
using detail::Reader;
FormKey link(const Reader& r, const Subrecord& sub, Cursor& c) {
  const auto offset = c.position();
  c.read_u32();
  return r.link_at(sub, offset);
}

NavmeshParent parent(const Reader& r, const Subrecord& sub, Cursor& c) {
  NavmeshParent p;
  p.crc = c.read_u32();
  const auto raw_world = Reader::u32(sub, c.position());
  p.world = link(r, sub, c);
  if (raw_world == 0) p.cell = link(r, sub, c);
  else {
    p.grid_y = static_cast<std::int16_t>(c.read_u16());
    p.grid_x = static_cast<std::int16_t>(c.read_u16());
  }
  return p;
}

std::array<float, 3> vec3(Cursor& c) { return {c.read_f32(), c.read_f32(), c.read_f32()}; }

void validate(const Reader& r, const Subrecord& sub) {
  if (!navmesh_mixed_formid_offsets(*r.ref().record, sub)) r.fail(sub.signature, "unsupported counted layout");
}

void require_navi_version(const Reader& r) {
  const auto* version = r.sized(sig("NVER"), 4);
  if (!version || Reader::u32(*version, 0) != 15) r.fail(sig("NVER"), "version 15 is required");
}

}

std::optional<NavmeshGeometry> decode_navmesh(const Environment& env, const RecordRef& ref) {
  const Reader r(env, ref, sig("NAVM"));
  const auto* sub = r.unique(sig("NVNM"));
  if (!sub) return std::nullopt;
  if (ref.record->header.form_version < 128) r.fail(sub->signature, "legacy form version is unsupported");
  validate(r, *sub);
  Cursor c(sub->data);
  NavmeshGeometry out;
  out.version = c.read_u32();
  if (out.version != 15) r.fail(sub->signature, "unsupported geometry version");
  out.parent = parent(r, *sub, c);
  auto count = c.read_u32();
  out.vertices.reserve(count);
  for (std::uint32_t i = 0; i < count; ++i) out.vertices.push_back(vec3(c));
  count = c.read_u32();
  out.triangles.reserve(count);
  for (std::uint32_t i = 0; i < count; ++i) {
    NavmeshTriangle t;
    for (auto& v : t.vertices) v = c.read_u16();
    for (auto& e : t.edges) e = static_cast<std::int16_t>(c.read_u16());
    t.clearance = c.read_f32(); t.traversal = c.read_u8();
    t.flags = c.read_u32();
    out.triangles.push_back(t);
  }
  count = c.read_u32();
  out.edges.reserve(count);
  for (std::uint32_t i = 0; i < count; ++i) {
    NavmeshEdgeLink e;
    e.type = c.read_u32(); e.navmesh = link(r, *sub, c);
    e.triangle = static_cast<std::int16_t>(c.read_u16()); e.edge = c.read_u8();
    out.edges.push_back(e);
  }
  for (const auto& t : out.triangles) {
    for (std::size_t i = 0; i < t.edges.size(); ++i) {
      const auto index = static_cast<std::size_t>(static_cast<std::uint16_t>(t.edges[i]));
      if (t.edge_is_extra(i) && index >= out.edges.size()) r.fail(sub->signature, "extra edge index is out of range");
    }
  }
  count = c.read_u32();
  out.doors.reserve(count);
  for (std::uint32_t i = 0; i < count; ++i) {
    NavmeshDoorLink d;
    d.triangle = static_cast<std::int16_t>(c.read_u16()); d.crc = c.read_u32(); d.door = link(r, *sub, c);
    out.doors.push_back(d);
  }
  out.opaque_tail = c.read_bytes(c.remaining());
  if (const auto* map = r.unique(sig("MNAM"))) {
    Cursor m(map->data);
    while (m.remaining() != 0) {
      if (m.remaining() < 6) r.fail(map->signature, "truncated entry");
      NavmeshPrecutEntry entry;
      entry.reference = link(r, *map, m);
      const auto precut_count = m.read_u16();
      if (m.remaining() < precut_count * 2u) r.fail(map->signature, "truncated entry");
      entry.triangles.reserve(precut_count);
      for (std::uint16_t i = 0; i < precut_count; ++i) entry.triangles.push_back(m.read_u16());
      out.precut.push_back(std::move(entry));
    }
  }
  return out;
}

std::optional<NavmeshCoverData> decode_navmesh_covers(const Environment& env, const RecordRef& ref) {
  const auto type = ref.record == nullptr ? Signature{} : ref.record->header.signature;
  const bool object = type == sig("STAT") || type == sig("FURN") || type == sig("ACTI");
  const Reader r(env, ref, object ? type : sig("NAVM"));
  const auto* sub = r.unique(sig("NVNM"));
  if (!sub) return std::nullopt;
  std::string error;
  auto raw = parse_raw_nvnm(sub->data, &error);
  if (!raw) r.fail(sub->signature, error);
  return NavmeshCoverData{std::move(raw->covers), std::move(raw->cover_map)};
}

std::vector<NavmeshInfo> decode_navmesh_info(const Environment& env, const RecordRef& ref) {
  const Reader r(env, ref, sig("NAVI"));
  require_navi_version(r);
  std::vector<NavmeshInfo> out;
  for (const auto& sub : ref.record->subrecords) {
    if (sub.signature != sig("NVMI")) continue;
    validate(r, sub);
    Cursor c(sub.data);
    NavmeshInfo info;
    info.navmesh = link(r, sub, c); info.flags = c.read_u32();
    info.location = vec3(c); info.preferred = c.read_f32();
    for (auto* keys : {&info.edges, &info.preferred_edges}) {
      const auto count = c.read_u32(); keys->reserve(count);
      for (std::uint32_t i = 0; i < count; ++i) keys->push_back(link(r, sub, c));
    }
    const auto count = c.read_u32(); info.doors.reserve(count);
    for (std::uint32_t i = 0; i < count; ++i) {
      NaviDoorLink d;
      d.crc = c.read_u32(); d.door = link(r, sub, c); info.doors.push_back(d);
    }
    info.has_island = c.read_u8() != 0;
    if (info.has_island) {
      const auto start = c.position();
      c.read_bytes(24);
      auto n = c.read_u32(); c.read_bytes(static_cast<std::size_t>(n) * 6);
      n = c.read_u32(); c.read_bytes(static_cast<std::size_t>(n) * 12);
      info.island = std::span{sub.data}.subspan(start, c.position() - start);
    }
    info.parent = parent(r, sub, c);
    out.push_back(std::move(info));
  }
  return out;
}

NavmeshPathData decode_navmesh_paths(const Environment& env, const RecordRef& ref) {
  const Reader r(env, ref, sig("NAVI"));
  require_navi_version(r);
  NavmeshPathData out;
  const auto* sub = r.unique(sig("NVPP"));
  if (!sub) return out;
  validate(r, *sub);
  Cursor c(sub->data);
  out.paths.resize(c.read_u32());
  for (auto& path : out.paths) {
    path.resize(c.read_u32());
    for (auto& key : path) key = link(r, *sub, c);
  }
  out.anchors.resize(c.read_u32());
  for (auto& anchor : out.anchors) {
    anchor.first = link(r, *sub, c);
    anchor.second = c.read_u32();
  }
  return out;
}

}

namespace fo4::env {
namespace {

bool triangle_in_range(const NavmeshGeometry& geometry, std::int16_t index) {
  if (index < 0 || static_cast<std::size_t>(index) >= geometry.triangles.size()) return false;
  for (const auto vertex : geometry.triangles[static_cast<std::size_t>(index)].vertices) {
    if (vertex >= geometry.vertices.size()) return false;
  }
  return true;
}

}

PathVerdict door_verdict(const std::optional<LockData>& lock, const DoorState& state) {
  if (!state.locked) return PathVerdict::passable;
  if (!lock || lock->level != k_lock_requires_key || lock->key.owner().empty()) return PathVerdict::unknown;
  return state.npc_has_key ? PathVerdict::needs_opening : PathVerdict::blocked;
}

PathVerdict edge_link_verdict(std::uint32_t link_type) {
  return link_type == 0 ? PathVerdict::passable : PathVerdict::unknown;
}

std::optional<TeleportLeg> teleport_leg(const Environment& env, const RecordRef& load_door,
                                        const DoorState& destination_state) {
  const auto placed = decode_placed_reference(env, load_door);
  if (!placed.teleport) return std::nullopt;
  TeleportLeg leg;
  leg.destination_door = placed.teleport->door;
  const RecordRef* door = env.winner(leg.destination_door);
  if (door == nullptr || !is_placed_reference_signature(door->record->header.signature)) return leg;
  const auto cell = env.cell_of(*door);
  if (!cell) return leg;
  leg.destination_cell = *cell;
  const auto destination = decode_placed_reference(env, *door);
  for (const auto& child : env.cell_children(leg.destination_cell)) {
    if (child.ref->record->header.signature != Signature::from_string("NAVM")) continue;
    const auto geometry = decode_navmesh(env, *child.ref);
    if (!geometry) continue;
    for (const auto& link : geometry->doors) {
      if (link.door != leg.destination_door) continue;
      if (!triangle_in_range(*geometry, link.triangle)) continue;
      leg.navmesh = child.ref->record->form_key;
      leg.triangle = link.triangle;
      leg.verdict = door_verdict(destination.lock, destination_state);
      return leg;
    }
  }
  return leg;
}

}

namespace fo4::env {
namespace {

using Vec = std::array<float, 3>;

struct Mesh {
  std::size_t order{0};
  FormKey key;
  NavmeshGeometry geometry;
  std::vector<std::vector<FormKey>> doors;
  std::vector<Vec> centroids;
};

using NodeKey = std::pair<const Mesh*, std::uint32_t>;

float distance(const Vec& a, const Vec& b) {
  const float dx = a[0] - b[0], dy = a[1] - b[1], dz = a[2] - b[2];
  return std::sqrt(dx * dx + dy * dy + dz * dz);
}

bool triangle_is_valid(const NavmeshGeometry& geometry, const NavmeshTriangle& t) {
  const auto count = geometry.vertices.size();
  const auto [a, b, c] = t.vertices;
  return a < count && b < count && c < count && a != b && b != c && a != c;
}

bool valid_triangle(const NavmeshGeometry& geometry, std::int64_t index) {
  return index >= 0 && static_cast<std::size_t>(index) < geometry.triangles.size() &&
         triangle_is_valid(geometry, geometry.triangles[static_cast<std::size_t>(index)]);
}

Vec edge_midpoint(const Mesh& mesh, std::uint32_t triangle, std::size_t edge) {
  const auto& v = mesh.geometry.triangles[triangle].vertices;
  const auto& a = mesh.geometry.vertices[v[edge]];
  const auto& b = mesh.geometry.vertices[v[(edge + 1) % 3]];
  return {(a[0] + b[0]) / 2.0f, (a[1] + b[1]) / 2.0f, (a[2] + b[2]) / 2.0f};
}

class Search {
public:
  Search(const Environment& env, const NavmeshPathOptions& options) : env_(env), options_(options) {}

  const Mesh* mesh(const FormKey& key, bool lenient) {
    const auto it = cache_.find(key);
    if (it != cache_.end()) return it->second.get();
    auto& slot = cache_[key];
    const auto* ref = env_.winner(key);
    if (ref == nullptr || ref->record->header.signature != Signature::from_string("NAVM")) return nullptr;
    try {
      auto geometry = decode_navmesh(env_, *ref);
      if (geometry) slot = build(key, std::move(*geometry));
    } catch (const std::exception&) {
      if (!lenient) throw;
    }
    return slot.get();
  }

  enum class Gate { open, needs_opening, closed };

  Gate gate(const Mesh& m, std::uint32_t triangle) {
    Gate out = Gate::open;
    for (const auto& door : m.doors[triangle]) {
      switch (verdict(door)) {
        case PathVerdict::passable: break;
        case PathVerdict::needs_opening: out = Gate::needs_opening; break;
        case PathVerdict::unknown:
          if (!options_.allow_unknown_doors) return Gate::closed;
          break;
        case PathVerdict::blocked: return Gate::closed;
      }
    }
    return out;
  }

  bool class_allowed(const Mesh& m, std::uint32_t triangle) const {
    return (m.geometry.triangles[triangle].traversal & options_.forbidden_class) == 0;
  }

private:
  std::unique_ptr<Mesh> build(const FormKey& key, NavmeshGeometry geometry) {
    auto out = std::make_unique<Mesh>();
    out->order = cache_.size();
    out->key = key;
    out->geometry = std::move(geometry);
    const auto& g = out->geometry;
    out->doors.resize(g.triangles.size());
    out->centroids.resize(g.triangles.size());
    for (std::size_t t = 0; t < g.triangles.size(); ++t) {
      if (!triangle_is_valid(g, g.triangles[t])) continue;
      for (std::size_t axis = 0; axis < 3; ++axis) {
        float sum = 0.0f;
        for (const auto v : g.triangles[t].vertices) sum += g.vertices[v][axis];
        out->centroids[t][axis] = sum / 3.0f;
      }
    }
    for (const auto& link : g.doors) {
      if (link.door.owner().empty() || !valid_triangle(g, link.triangle)) continue;
      out->doors[static_cast<std::size_t>(link.triangle)].push_back(link.door);
    }
    return out;
  }

  PathVerdict verdict(const FormKey& door) {
    const auto it = verdicts_.find(door);
    if (it != verdicts_.end()) return it->second;
    DoorState state;
    for (const auto& [key, value] : options_.door_states) {
      if (key == door) state = value;
    }
    std::optional<LockData> lock;
    const auto* ref = env_.winner(door);
    if (ref != nullptr && is_placed_reference_signature(ref->record->header.signature)) {
      try {
        lock = decode_placed_reference(env_, *ref).lock;
      } catch (const std::exception&) {
        lock.reset();
      }
    }
    return verdicts_[door] = door_verdict(lock, state);
  }

  const Environment& env_;
  const NavmeshPathOptions& options_;
  std::map<FormKey, std::unique_ptr<Mesh>> cache_;
  std::map<FormKey, PathVerdict> verdicts_;
};

struct Record {
  float g{std::numeric_limits<float>::infinity()};
  NodeKey parent{nullptr, 0};
  bool via_link{false};
  bool needs_opening{false};
};

struct Entry {
  float f;
  float g;
  NodeKey node;
};

struct Later {
  bool operator()(const Entry& a, const Entry& b) const {
    return std::tuple(a.f, a.node.first->order, a.node.second) > std::tuple(b.f, b.node.first->order, b.node.second);
  }
};

}

NavmeshPath find_navmesh_path(const Environment& env, const FormKey& start_navmesh, std::uint32_t start_triangle,
                              const FormKey& goal_navmesh, std::uint32_t goal_triangle,
                              const NavmeshPathOptions& options) {
  Search search(env, options);
  NavmeshPath out;
  const Mesh* start_mesh = search.mesh(start_navmesh, false);
  const Mesh* goal_mesh = search.mesh(goal_navmesh, false);
  if (start_mesh == nullptr || goal_mesh == nullptr || !valid_triangle(start_mesh->geometry, start_triangle) ||
      !valid_triangle(goal_mesh->geometry, goal_triangle)) {
    out.status = NavmeshPathStatus::invalid_endpoint;
    return out;
  }

  const NodeKey start{start_mesh, start_triangle};
  const NodeKey goal{goal_mesh, goal_triangle};
  const Vec goal_point = goal_mesh->centroids[goal_triangle];
  const auto heuristic = [&](const NodeKey& n) {
    return n.first == goal_mesh ? distance(n.first->centroids[n.second], goal_point) : 0.0f;
  };

  std::map<NodeKey, Record> records;
  std::priority_queue<Entry, std::vector<Entry>, Later> open;
  const auto admit = [&](const NodeKey& n, Search::Gate& gate) {
    return search.class_allowed(*n.first, n.second) && (gate = search.gate(*n.first, n.second)) != Search::Gate::closed;
  };

  Search::Gate gate = Search::Gate::open;
  if (!admit(start, gate)) return out;
  records[start] = {0.0f, {nullptr, 0}, false, gate == Search::Gate::needs_opening};
  open.push({heuristic(start), 0.0f, start});

  const auto relax = [&](const NodeKey& from, float g_from, const Mesh* to_mesh, std::uint32_t to_triangle,
                         float step, bool via_link) {
    const NodeKey to{to_mesh, to_triangle};
    Search::Gate to_gate = Search::Gate::open;
    if (!admit(to, to_gate)) return;
    const float g = g_from + step;
    auto& record = records[to];
    if (!(g < record.g)) return;
    record = {g, from, via_link, to_gate == Search::Gate::needs_opening};
    open.push({g + heuristic(to), g, to});
  };

  while (!open.empty()) {
    const Entry current = open.top();
    open.pop();
    if (current.g > records[current.node].g) continue;
    if (current.node == goal) break;
    const Mesh& mesh = *current.node.first;
    const auto triangle = current.node.second;
    const auto& tri = mesh.geometry.triangles[triangle];
    for (std::size_t e = 0; e < 3; ++e) {
      const auto slot = tri.edges[e];
      if (slot < 0) continue;
      if (!tri.edge_is_extra(e)) {
        if (!valid_triangle(mesh.geometry, slot)) continue;
        const auto next = static_cast<std::uint32_t>(slot);
        relax(current.node, current.g, &mesh, next, distance(mesh.centroids[triangle], mesh.centroids[next]), false);
        continue;
      }
      if (static_cast<std::size_t>(slot) >= mesh.geometry.edges.size()) continue;
      const auto& link = mesh.geometry.edges[static_cast<std::size_t>(slot)];
      if (link.navmesh.owner().empty() || link.edge > 2) continue;
      if (edge_link_verdict(link.type) == PathVerdict::unknown && !options.allow_unknown_links) continue;
      const Mesh* target = search.mesh(link.navmesh, true);
      if (target == nullptr || !valid_triangle(target->geometry, link.triangle)) continue;
      const auto next = static_cast<std::uint32_t>(link.triangle);
      const float step = distance(mesh.centroids[triangle], edge_midpoint(mesh, triangle, e)) +
                         distance(edge_midpoint(*target, next, link.edge), target->centroids[next]);
      relax(current.node, current.g, target, next, step, true);
    }
  }

  const auto found = records.find(goal);
  if (found == records.end() || found->second.g == std::numeric_limits<float>::infinity()) return out;
  out.status = NavmeshPathStatus::found;
  out.cost = found->second.g;
  for (NodeKey at = goal;;) {
    const auto& record = records[at];
    out.nodes.push_back({at.first->key, at.second, record.via_link, record.needs_opening});
    if (at == start) break;
    at = record.parent;
  }
  std::reverse(out.nodes.begin(), out.nodes.end());
  return out;
}

}

namespace fo4::env {
namespace {

using detail::Reader;
using Vec = std::array<float, 3>;

constexpr float k_min_inset_length = 1e-4f;

Vec to_walk_space(const Vec& p) {
  return {p[0] * k_walk_metres_per_unit, p[2] * k_walk_metres_per_unit, -p[1] * k_walk_metres_per_unit};
}

std::optional<std::size_t> valid_walk_triangle(const NavmeshGeometry& geometry, std::int64_t index) {
  if (index < 0 || static_cast<std::size_t>(index) >= geometry.triangles.size()) return std::nullopt;
  if (!triangle_is_valid(geometry, geometry.triangles[static_cast<std::size_t>(index)])) return std::nullopt;
  return static_cast<std::size_t>(index);
}

struct EdgePoints {
  Vec middle;
  Vec centroid;
};

EdgePoints edge_points(const NavmeshGeometry& geometry, std::size_t triangle, std::size_t edge) {
  const auto& v = geometry.triangles[triangle].vertices;
  const auto a = to_walk_space(geometry.vertices[v[edge]]);
  const auto b = to_walk_space(geometry.vertices[v[(edge + 1) % 3]]);
  const auto c = to_walk_space(geometry.vertices[v[(edge + 2) % 3]]);
  EdgePoints out;
  for (std::size_t i = 0; i < 3; ++i) {
    out.middle[i] = (a[i] + b[i]) / 2.0f;
    out.centroid[i] = (a[i] + b[i] + c[i]) / 3.0f;
  }
  return out;
}

std::optional<Vec> inset(const EdgePoints& points, float reach) {
  Vec inward;
  float length_squared = 0.0f;
  for (std::size_t i = 0; i < 3; ++i) {
    inward[i] = points.centroid[i] - points.middle[i];
    length_squared += inward[i] * inward[i];
  }
  const float length = std::sqrt(length_squared);
  if (!(length >= k_min_inset_length)) return std::nullopt;
  const float step = std::min(reach, length * 0.5f);
  Vec out;
  for (std::size_t i = 0; i < 3; ++i) out[i] = points.middle[i] + inward[i] / length * step;
  return out;
}

class TargetCache {
public:
  TargetCache(const Environment& env, const FormKey& own_key, const NavmeshGeometry& own)
      : env_(env), own_key_(own_key), own_(own) {}

  const NavmeshGeometry* find(const FormKey& key) {
    if (key == own_key_) return &own_;
    const auto it = cache_.find(key);
    if (it != cache_.end()) return it->second ? &*it->second : nullptr;
    auto& slot = cache_[key];
    const auto* ref = env_.winner(key);
    if (ref != nullptr && ref->record->header.signature == sig("NAVM")) {
      try {
        slot = decode_navmesh(env_, *ref);
      } catch (const std::exception&) {
        slot.reset();
      }
    }
    return slot ? &*slot : nullptr;
  }

private:
  const Environment& env_;
  const FormKey& own_key_;
  const NavmeshGeometry& own_;
  std::map<FormKey, std::optional<NavmeshGeometry>> cache_;
};

void collect_links(const NavmeshGeometry& geometry, TargetCache& targets, float reach, WalkView& out) {
  for (std::size_t t = 0; t < geometry.triangles.size(); ++t) {
    if (!valid_walk_triangle(geometry, static_cast<std::int64_t>(t))) continue;
    const auto& triangle = geometry.triangles[t];
    for (std::size_t e = 0; e < 3; ++e) {
      if (!triangle.edge_is_extra(e)) continue;
      const auto slot = triangle.edges[e];
      if (slot < 0 || static_cast<std::size_t>(slot) >= geometry.edges.size()) continue;
      const auto& link = geometry.edges[static_cast<std::size_t>(slot)];
      if (link.navmesh.owner().empty() || link.edge > 2) continue;
      const auto* destination = targets.find(link.navmesh);
      if (destination == nullptr) continue;
      const auto target = valid_walk_triangle(*destination, link.triangle);
      if (!target) continue;
      const auto start = inset(edge_points(geometry, t, e), reach);
      const auto end = inset(edge_points(*destination, *target, link.edge), reach);
      if (!start || !end) continue;
      out.links.push_back({*start, *end, static_cast<std::uint32_t>(t), static_cast<std::uint8_t>(e), link.navmesh,
                           static_cast<std::uint32_t>(*target), link.edge, edge_link_verdict(link.type)});
    }
  }
}

void collect_doors(const NavmeshGeometry& geometry, WalkView& out) {
  std::map<FormKey, std::size_t> index;
  for (const auto& link : geometry.doors) {
    if (link.door.owner().empty()) continue;
    const auto triangle = valid_walk_triangle(geometry, link.triangle);
    if (!triangle) continue;
    const auto [it, inserted] = index.try_emplace(link.door, out.doors.size());
    if (inserted) out.doors.push_back({link.door, {}});
    out.doors[it->second].triangles.push_back(static_cast<std::uint32_t>(*triangle));
  }
  for (auto& door : out.doors) {
    std::sort(door.triangles.begin(), door.triangles.end());
    door.triangles.erase(std::unique(door.triangles.begin(), door.triangles.end()), door.triangles.end());
  }
}

}

std::optional<WalkView> build_walk_view(const Environment& env, const RecordRef& navmesh, float inset_metres) {
  const auto geometry = decode_navmesh(env, navmesh);
  if (!geometry) return std::nullopt;
  WalkView out;
  out.navmesh = navmesh.record->form_key;
  out.has_grid = !geometry->parent.world.owner().empty();
  if (out.has_grid) {
    out.grid_x = geometry->parent.grid_x;
    out.grid_y = geometry->parent.grid_y;
  }
  out.vertices.reserve(geometry->vertices.size());
  for (const auto& vertex : geometry->vertices) out.vertices.push_back(to_walk_space(vertex));
  out.triangles.reserve(geometry->triangles.size());
  out.triangle_class.reserve(geometry->triangles.size());
  for (const auto& triangle : geometry->triangles) {
    if (triangle_is_valid(*geometry, triangle)) {
      out.triangles.push_back({triangle.vertices[0], triangle.vertices[1], triangle.vertices[2]});
      out.triangle_class.push_back(triangle.traversal);
    } else {
      out.triangles.push_back({0, 0, 0});
      out.triangle_class.push_back(0);
      ++out.skipped_triangles;
    }
  }
  TargetCache targets(env, out.navmesh, *geometry);
  collect_links(*geometry, targets, inset_metres, out);
  collect_doors(*geometry, out);
  return out;
}

std::optional<AgentProfile> agent_profile(const Environment& env, const std::optional<FormKey>& race) {
  AgentProfile out;
  out.radius = k_walk_default_radius_units * k_walk_metres_per_unit;
  out.height = k_walk_default_height_units * k_walk_metres_per_unit;
  if (!race) return out;
  const auto* ref = env.winner(*race);
  if (ref == nullptr || ref->record->header.signature != sig("RACE")) return std::nullopt;
  const Reader reader(env, *ref, sig("RACE"));
  for (const auto& sub : ref->record->subrecords) {
    if (sub.signature != sig("DATA")) continue;
    const auto version = ref->record->header.form_version;
    const std::size_t flags2_at = (version >= 109 ? 32 : 16) + 32 + (version >= 124 ? 4 : 0) + (version < 89 ? 12 : 0) + 20;
    if (sub.data.size() < flags2_at + 4) reader.fail(sub.signature, "is too short to hold Flags 2");
    out.large = (Reader::u32(sub, flags2_at) & k_race_flags2_large_pathing) != 0;
    out.forbidden_class = out.large ? k_walk_class_large_forbidden : 0;
    return out;
  }
  reader.fail(sig("DATA"), "is missing");
}

}
