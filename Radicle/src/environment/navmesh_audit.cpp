#include "fo4/environment/navmesh_audit.hpp"
#include "fo4/core/constants.hpp"

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <exception>
#include <map>
#include <numeric>
#include <optional>
#include <set>
#include <tuple>
#include <utility>

namespace fo4::env {
namespace {

constexpr auto k_navm = Signature::from_string("NAVM");

using Grid = std::tuple<FormKey, int, int>;

NavmeshAuditResult audit_navmesh_impl(std::span<const NavmeshAuditMesh> meshes, const std::set<Grid>& neighbours);

bool is_exterior(const NavmeshGeometry& geometry) { return !geometry.parent.world.owner().empty(); }

bool triangle_ok(const NavmeshGeometry& geometry, const NavmeshTriangle& t) {
  const auto count = geometry.vertices.size();
  const auto [a, b, c] = t.vertices;
  return a < count && b < count && c < count && a != b && b != c && a != c;
}

// Invariant: a component's root is its lowest triangle position, so the root names the component.
class Components {
public:
  explicit Components(std::size_t count) : parent_(count) { std::iota(parent_.begin(), parent_.end(), std::size_t{0}); }

  std::size_t find(std::size_t at) {
    while (parent_[at] != at) {
      parent_[at] = parent_[parent_[at]];
      at = parent_[at];
    }
    return at;
  }

  void unite(std::size_t a, std::size_t b) {
    a = find(a);
    b = find(b);
    if (a == b) return;
    parent_[std::max(a, b)] = std::min(a, b);
  }

private:
  std::vector<std::size_t> parent_;
};

std::optional<std::pair<int, int>> boundary_side(const NavmeshGeometry& geometry, std::size_t triangle,
                                                 std::size_t edge) {
  const auto& v = geometry.triangles[triangle].vertices;
  const auto& a = geometry.vertices[v[edge]];
  const auto& b = geometry.vertices[v[(edge + 1) % 3]];
  const float left = static_cast<float>(geometry.parent.grid_x) * k_cell_world_units_f32;
  const float bottom = static_cast<float>(geometry.parent.grid_y) * k_cell_world_units_f32;
  const auto on = [](float p, float q, float line) {
    return std::fabs(p - line) <= k_audit_border_tolerance && std::fabs(q - line) <= k_audit_border_tolerance;
  };
  if (on(a[0], b[0], left)) return std::pair{-1, 0};
  if (on(a[0], b[0], left + k_cell_world_units_f32)) return std::pair{1, 0};
  if (on(a[1], b[1], bottom)) return std::pair{0, -1};
  if (on(a[1], b[1], bottom + k_cell_world_units_f32)) return std::pair{0, 1};
  return std::nullopt;
}

void collect(const Environment& env, const FormKey& cell, std::vector<const RecordRef*>& refs,
             std::set<FormKey>& seen) {
  for (const auto& child : env.cell_children(cell)) {
    if (child.ref == nullptr || child.ref->record->header.signature != k_navm) continue;
    if (seen.insert(child.ref->record->form_key).second) refs.push_back(child.ref);
  }
}

std::optional<NavmeshGeometry> decode_or_note(const Environment& env, const RecordRef& ref,
                                              std::vector<FormKey>& unreadable) {
  try {
    auto geometry = decode_navmesh(env, ref);
    if (!geometry) unreadable.push_back(ref.record->form_key);
    return geometry;
  } catch (const std::exception&) {
    unreadable.push_back(ref.record->form_key);
    return std::nullopt;
  }
}

NavmeshAuditResult audit_refs(const Environment& env, const std::vector<const RecordRef*>& refs) {
  std::vector<NavmeshAuditMesh> meshes;
  std::vector<FormKey> unreadable;
  for (const auto* ref : refs) {
    if (auto geometry = decode_or_note(env, *ref, unreadable))
      meshes.push_back({ref->record->form_key, std::move(*geometry)});
  }
  auto result = audit_navmesh_impl(meshes, {});
  result.unreadable = std::move(unreadable);
  return result;
}

NavmeshAuditResult audit_navmesh_impl(std::span<const NavmeshAuditMesh> meshes, const std::set<Grid>& neighbours) {
  NavmeshAuditResult out;
  out.navmeshes = meshes.size();

  std::map<FormKey, std::size_t> index;
  std::vector<std::size_t> base(meshes.size() + 1, 0);
  std::set<Grid> grids = neighbours;
  for (std::size_t m = 0; m < meshes.size(); ++m) {
    index.emplace(meshes[m].key, m);
    base[m + 1] = base[m] + meshes[m].geometry.triangles.size();
    const auto& parent = meshes[m].geometry.parent;
    if (is_exterior(meshes[m].geometry)) grids.emplace(parent.world, parent.grid_x, parent.grid_y);
  }
  const std::size_t total = base.back();
  out.triangles = total;

  std::vector<bool> valid(total, false);
  std::vector<std::size_t> owner(total, 0);
  for (std::size_t m = 0; m < meshes.size(); ++m) {
    const auto& g = meshes[m].geometry;
    for (std::size_t t = 0; t < g.triangles.size(); ++t) {
      owner[base[m] + t] = m;
      valid[base[m] + t] = triangle_ok(g, g.triangles[t]);
      if (!valid[base[m] + t]) ++out.skipped_triangles;
    }
  }

  const auto resolves = [&](std::size_t m, std::int64_t triangle) {
    return triangle >= 0 && static_cast<std::size_t>(triangle) < meshes[m].geometry.triangles.size() &&
           valid[base[m] + static_cast<std::size_t>(triangle)];
  };

  Components parts(total);
  std::vector<bool> external(total, false);
  const auto broken = [&](std::size_t m, std::size_t t, std::size_t e, const FormKey& target) {
    NavmeshAuditFinding finding;
    finding.kind = NavmeshAuditKind::broken_link;
    finding.navmesh = meshes[m].key;
    finding.triangle = static_cast<std::uint32_t>(t);
    finding.edge = static_cast<std::uint8_t>(e);
    finding.target = target;
    out.findings.push_back(std::move(finding));
  };

  for (std::size_t m = 0; m < meshes.size(); ++m) {
    const auto& g = meshes[m].geometry;
    for (std::size_t t = 0; t < g.triangles.size(); ++t) {
      const std::size_t self = base[m] + t;
      if (!valid[self]) continue;
      const auto& tri = g.triangles[t];
      for (std::size_t e = 0; e < 3; ++e) {
        const auto slot = tri.edges[e];
        if (slot < 0) {
          if (!is_exterior(g)) continue;
          const auto side = boundary_side(g, t, e);
          if (!side) continue;
          const Grid across{g.parent.world, g.parent.grid_x + side->first, g.parent.grid_y + side->second};
          if (grids.count(across) == 0) {
            ++out.outer_edges;
            continue;
          }
          NavmeshAuditFinding finding;
          finding.kind = NavmeshAuditKind::open_border_edge;
          finding.navmesh = meshes[m].key;
          finding.triangle = static_cast<std::uint32_t>(t);
          finding.edge = static_cast<std::uint8_t>(e);
          out.findings.push_back(std::move(finding));
          continue;
        }
        if (!tri.edge_is_extra(e)) {
          if (!resolves(m, slot)) broken(m, t, e, meshes[m].key);
          else parts.unite(self, base[m] + static_cast<std::size_t>(slot));
          continue;
        }
        if (static_cast<std::size_t>(slot) >= g.edges.size()) {
          broken(m, t, e, FormKey{});
          continue;
        }
        const auto& link = g.edges[static_cast<std::size_t>(slot)];
        if (link.navmesh.owner().empty() || link.edge > 2) {
          broken(m, t, e, link.navmesh);
          continue;
        }
        const auto target = index.find(link.navmesh);
        if (target == index.end()) {
          external[self] = true;
          continue;
        }
        if (!resolves(target->second, link.triangle)) broken(m, t, e, link.navmesh);
        else parts.unite(self, base[target->second] + static_cast<std::size_t>(link.triangle));
      }
    }
  }

  std::vector<std::size_t> size(total, 0);
  std::vector<bool> reaches_outside(total, false);
  for (std::size_t at = 0; at < total; ++at) {
    if (!valid[at]) continue;
    const auto root = parts.find(at);
    ++size[root];
    if (external[at]) reaches_outside[root] = true;
  }
  std::optional<std::size_t> largest;
  for (std::size_t at = 0; at < total; ++at) {
    if (!valid[at] || parts.find(at) != at) continue;
    ++out.components;
    if (!largest || size[at] > size[*largest]) largest = at;
  }
  for (std::size_t at = 0; at < total; ++at) {
    if (!valid[at] || parts.find(at) != at || at == largest || reaches_outside[at]) continue;
    NavmeshAuditFinding finding;
    finding.kind = NavmeshAuditKind::island;
    finding.navmesh = meshes[owner[at]].key;
    finding.triangle = static_cast<std::uint32_t>(at - base[owner[at]]);
    finding.size = size[at];
    out.findings.push_back(std::move(finding));
  }
  return out;
}

}  // namespace

NavmeshAuditResult audit_navmesh_set(std::span<const NavmeshAuditMesh> meshes) { return audit_navmesh_impl(meshes, {}); }

NavmeshAuditResult audit_cell_navmeshes(const Environment& env, const FormKey& cell) {
  std::vector<const RecordRef*> refs;
  std::set<FormKey> seen;
  collect(env, cell, refs, seen);
  std::vector<NavmeshAuditMesh> meshes;
  std::vector<FormKey> unreadable;
  std::set<Grid> own;
  std::optional<FormKey> world;
  for (const auto* ref : refs) {
    auto geometry = decode_or_note(env, *ref, unreadable);
    if (!geometry) continue;
    if (is_exterior(*geometry)) {
      world = geometry->parent.world;
      own.emplace(geometry->parent.world, geometry->parent.grid_x, geometry->parent.grid_y);
    }
    meshes.push_back({ref->record->form_key, std::move(*geometry)});
  }
  std::set<Grid> neighbours;
  if (world) {
    const auto near = [&](const NavmeshGeometry& g) {
      return std::any_of(own.begin(), own.end(), [&](const Grid& o) {
        return std::get<0>(o) == g.parent.world && std::abs(std::get<1>(o) - g.parent.grid_x) <= 1 &&
               std::abs(std::get<2>(o) - g.parent.grid_y) <= 1;
      });
    };
    std::vector<const RecordRef*> all;
    std::set<FormKey> seen_all;
    if (const auto* top = env.worldspace_top_cell(*world)) collect(env, top->record->form_key, all, seen_all);
    for (const auto* c : env.worldspace_cells(*world)) collect(env, c->record->form_key, all, seen_all);
    for (const auto* ref : all) {
      if (seen.count(ref->record->form_key) != 0) continue;
      const auto geometry = decode_or_note(env, *ref, unreadable);
      if (geometry && is_exterior(*geometry) && near(*geometry))
        neighbours.emplace(geometry->parent.world, geometry->parent.grid_x, geometry->parent.grid_y);
    }
  }
  auto result = audit_navmesh_impl(meshes, neighbours);
  result.unreadable = std::move(unreadable);
  return result;
}

NavmeshAuditResult audit_worldspace_navmeshes(const Environment& env, const FormKey& world) {
  std::vector<const RecordRef*> refs;
  std::set<FormKey> seen;
  if (const auto* top = env.worldspace_top_cell(world)) collect(env, top->record->form_key, refs, seen);
  for (const auto* cell : env.worldspace_cells(world)) collect(env, cell->record->form_key, refs, seen);
  return audit_refs(env, refs);
}

}  // namespace fo4::env
