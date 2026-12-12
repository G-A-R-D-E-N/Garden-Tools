#include "fo4/navmesh/collect.hpp"

#include "fo4/core/constants.hpp"
#include "fo4/environment/cell_view.hpp"
#include "fo4/environment/terrain.hpp"
#include "fo4/lod/mesh_geometry.hpp"
#include "fo4/lod/object_candidates.hpp"
#include "fo4/nif/collision/collision_plain.hpp"
#include "fo4/nif/havok/hknp_encode.hpp"

#include <algorithm>
#include <cmath>
#include <iterator>
#include <map>
#include <string>

namespace fo4::navmesh {
namespace {

using Basis = std::array<float, 9>;

struct Xf {
  Basis m{1, 0, 0, 0, 1, 0, 0, 0, 1};
  Vertex t{};
  float s{1.0f};
};

Vertex rotate(const Basis& m, const Vertex& p) {
  return {m[0] * p[0] + m[1] * p[1] + m[2] * p[2], m[3] * p[0] + m[4] * p[1] + m[5] * p[2],
          m[6] * p[0] + m[7] * p[1] + m[8] * p[2]};
}

Vertex apply(const Xf& x, const Vertex& p) {
  const auto r = rotate(x.m, {p[0] * x.s, p[1] * x.s, p[2] * x.s});
  return {r[0] + x.t[0], r[1] + x.t[1], r[2] + x.t[2]};
}

Xf placement(const std::array<float, 3>& position, const std::array<float, 3>& rotation, float scale) {
  Xf x;
  x.m = lod::lod_placement_basis(rotation);
  x.t = position;
  x.s = scale > 0.0f ? scale : 1.0f;
  return x;
}

Xf compose(const Xf& outer, const Xf& inner) {
  Xf out;
  for (std::size_t r = 0; r < 3; ++r) {
    for (std::size_t c = 0; c < 3; ++c) {
      out.m[3 * r + c] = outer.m[3 * r] * inner.m[c] + outer.m[3 * r + 1] * inner.m[3 + c] + outer.m[3 * r + 2] * inner.m[6 + c];
    }
  }
  out.s = outer.s * inner.s;
  const auto moved = rotate(outer.m, {inner.t[0] * outer.s, inner.t[1] * outer.s, inner.t[2] * outer.s});
  out.t = {outer.t[0] + moved[0], outer.t[1] + moved[1], outer.t[2] + moved[2]};
  return out;
}

Vertex to_game(const nif::PlainBody& body, const Vertex& q) {
  const auto p = rotate(body.basis, q);
  const Vertex e{p[0] + body.origin[0], p[1] + body.origin[1], p[2] + body.origin[2]};
  const auto& o = body.owner_transform;
  const auto n = rotate(o.rotation, {e[0] * o.scale, e[1] * o.scale, e[2] * o.scale});
  const Vertex node{n[0] + o.translation[0], n[1] + o.translation[1], n[2] + o.translation[2]};
  const float units = nif::k_hknp_game_units_per_metre;
  return {node[0] * units, -node[2] * units, node[1] * units};
}

void emit_box(const nif::PlainBody& body, const std::vector<Vertex>& corners, std::vector<SoupTriangle>& out) {
  static constexpr int faces[12][3] = {{0, 1, 3}, {0, 3, 2}, {4, 6, 7}, {4, 7, 5}, {0, 4, 5}, {0, 5, 1},
                                       {2, 3, 7}, {2, 7, 6}, {0, 2, 6}, {0, 6, 4}, {1, 5, 7}, {1, 7, 3}};
  std::vector<Vertex> world;
  Vertex centre{};
  for (const auto& c : corners) {
    world.push_back(to_game(body, c));
    for (std::size_t a = 0; a < 3; ++a) centre[a] += world.back()[a] / 8.0f;
  }
  for (const auto& f : faces) {
    SoupTriangle tri;
    tri.p = {world[static_cast<std::size_t>(f[0])], world[static_cast<std::size_t>(f[1])], world[static_cast<std::size_t>(f[2])]};
    const auto& a = tri.p[0];
    const auto& b = tri.p[1];
    const auto& c = tri.p[2];
    const Vertex n{(b[1] - a[1]) * (c[2] - a[2]) - (b[2] - a[2]) * (c[1] - a[1]),
                   (b[2] - a[2]) * (c[0] - a[0]) - (b[0] - a[0]) * (c[2] - a[2]),
                   (b[0] - a[0]) * (c[1] - a[1]) - (b[1] - a[1]) * (c[0] - a[0])};
    const float facing = n[0] * (a[0] - centre[0]) + n[1] * (a[1] - centre[1]) + n[2] * (a[2] - centre[2]);
    if (facing < 0.0f) std::swap(tri.p[1], tri.p[2]);
    out.push_back(tri);
  }
}

std::vector<SoupTriangle> nif_soup(const nif::NifFile& file) {
  std::vector<SoupTriangle> out;
  const auto blobs = nif::read_collision_blobs(file);
  auto plain = nif::build_plain_collision(blobs);
  nif::attach_collision_owners(plain, file, blobs);
  for (const auto& body : plain.bodies) {
    if (body.dynamic || body.trigger_type != 0) continue;
    for (std::size_t k = body.first_shape; k < body.first_shape + body.shape_count && k < plain.shapes.size(); ++k) {
      const auto& shape = plain.shapes[k];
      if (shape.kind == nif::PlainShapeKind::triangle_mesh) {
        for (std::size_t i = 0; i + 2 < shape.indices.size(); i += 3) {
          SoupTriangle tri;
          for (std::size_t v = 0; v < 3; ++v) {
            const std::size_t at = static_cast<std::size_t>(shape.indices[i + v]) * 3;
            if (at + 2 >= shape.points.size()) break;
            tri.p[v] = to_game(body, {shape.points[at], shape.points[at + 1], shape.points[at + 2]});
          }
          out.push_back(tri);
        }
      } else if (shape.kind == nif::PlainShapeKind::box) {
        std::vector<Vertex> corners;
        for (int c = 0; c < 8; ++c) {
          const Vertex local{(c & 1 ? 1.0f : -1.0f) * shape.half_extents[0], (c & 2 ? 1.0f : -1.0f) * shape.half_extents[1],
                             (c & 4 ? 1.0f : -1.0f) * shape.half_extents[2]};
          const auto r = rotate(shape.basis, local);
          corners.push_back({r[0] + shape.origin[0], r[1] + shape.origin[1], r[2] + shape.origin[2]});
        }
        emit_box(body, corners, out);
      } else if (shape.kind == nif::PlainShapeKind::convex_hull && shape.points.size() >= 9) {
        Vertex lo{shape.points[0], shape.points[1], shape.points[2]};
        Vertex hi = lo;
        for (std::size_t i = 0; i + 2 < shape.points.size(); i += 3) {
          for (std::size_t a = 0; a < 3; ++a) {
            lo[a] = std::min(lo[a], shape.points[i + a]);
            hi[a] = std::max(hi[a], shape.points[i + a]);
          }
        }
        std::vector<Vertex> corners;
        for (int c = 0; c < 8; ++c) corners.push_back({c & 1 ? hi[0] : lo[0], c & 2 ? hi[1] : lo[1], c & 4 ? hi[2] : lo[2]});
        emit_box(body, corners, out);
      }
    }
  }
  return out;
}

void add_land(const env::Environment& environment, const FormKey& cell, std::int32_t gx, std::int32_t gy, CellSoup& out) {
  for (const auto& child : environment.cell_children(cell)) {
    if (child.ref->record->header.signature != Signature::from_string("LAND")) continue;
    const auto land = env::decode_landscape(environment, *child.ref);
    const auto grid = env::decode_land_heights(land);
    if (!grid) continue;
    constexpr std::size_t n = env::k_land_grid;
    const auto at = [&](std::size_t r, std::size_t c) {
      return Vertex{static_cast<float>(gx) * k_cell_world_units_f32 + static_cast<float>(c) * 128.0f,
                    static_cast<float>(gy) * k_cell_world_units_f32 + static_cast<float>(r) * 128.0f, grid->heights[r * n + c]};
    };
    for (std::size_t r = 0; r + 1 < n; ++r) {
      for (std::size_t c = 0; c + 1 < n; ++c) {
        const auto p00 = at(r, c), p10 = at(r, c + 1), p01 = at(r + 1, c), p11 = at(r + 1, c + 1);
        if ((r + c) % 2 == 0) {
          out.triangles.push_back({{p00, p10, p11}});
          out.triangles.push_back({{p00, p11, p01}});
        } else {
          out.triangles.push_back({{p00, p10, p01}});
          out.triangles.push_back({{p10, p11, p01}});
        }
        out.land_triangles += 2;
      }
    }
  }
}

}  // namespace

std::vector<SoupTriangle> place_soup(std::span<const SoupTriangle> model, const std::array<float, 3>& position,
                                     const std::array<float, 3>& rotation, float scale) {
  const auto xf = placement(position, rotation, scale);
  std::vector<SoupTriangle> out;
  out.reserve(model.size());
  for (const auto& tri : model) out.push_back({{apply(xf, tri.p[0]), apply(xf, tri.p[1]), apply(xf, tri.p[2])}});
  return out;
}

std::optional<float> ground_below(std::span<const SoupTriangle> soup, float x, float y, float z, float reach) {
  std::optional<float> best;
  for (const auto& tri : soup) {
    const auto& a = tri.p[0];
    const auto& b = tri.p[1];
    const auto& c = tri.p[2];
    const float det = (b[0] - a[0]) * (c[1] - a[1]) - (b[1] - a[1]) * (c[0] - a[0]);
    if (!(det > 1e-6f)) continue;
    const float u = ((x - a[0]) * (c[1] - a[1]) - (y - a[1]) * (c[0] - a[0])) / det;
    const float v = ((b[0] - a[0]) * (y - a[1]) - (b[1] - a[1]) * (x - a[0])) / det;
    if (u < -1e-4f || v < -1e-4f || u + v > 1.0001f) continue;
    const float h = a[2] + u * (b[2] - a[2]) + v * (c[2] - a[2]);
    if (h > z + reach) continue;
    if (!best || h > *best) best = h;
  }
  return best;
}

CellSoup collect_cell_soup(const env::Environment& environment, const archive::AssetResolver& assets, const FormKey& cell) {
  CellSoup out;
  const auto listing = env::list_cell_references(environment, cell);
  out.interior = listing.cell.interior;
  if (listing.cell.grid) out.grid = std::make_pair(listing.cell.grid->x, listing.cell.grid->y);
  lod::MeshGeometryReader reader(assets);
  std::map<std::string, std::vector<SoupTriangle>> cache;
  const auto model = [&](const std::string& path) -> const std::vector<SoupTriangle>& {
    auto found = cache.find(path);
    if (found != cache.end()) return found->second;
    ++out.models;
    std::vector<SoupTriangle> soup;
    const auto* file = path.empty() ? nullptr : reader.nif(path);
    if (file != nullptr) soup = nif_soup(*file);
    if (soup.empty()) ++out.models_without_collision;
    return cache.emplace(path, std::move(soup)).first->second;
  };
  const auto add = [&](const std::string& path, const Xf& xf) {
    for (const auto& tri : model(path)) out.triangles.push_back({{apply(xf, tri.p[0]), apply(xf, tri.p[1]), apply(xf, tri.p[2])}});
  };
  for (const auto& ref : listing.references) {
    if (ref.initially_disabled || !ref.base_info || ref.base_info->editor_marker) continue;
    const auto& base = *ref.base_info;
    const auto& t = ref.transform;
    const auto xf = placement({t.x, t.y, t.z}, {t.rx, t.ry, t.rz}, ref.scale);
    static const Signature solid[] = {Signature::from_string("STAT"), Signature::from_string("SCOL"),
                                      Signature::from_string("MSTT"), Signature::from_string("FURN")};
    if (std::find(std::begin(solid), std::end(solid), base.signature) == std::end(solid)) continue;
    if (!base.scol_parts.empty()) {
      for (const auto& part : base.scol_parts) {
        for (const auto& p : part.placements) add(part.model_path, compose(xf, placement({p.x, p.y, p.z}, {p.rx, p.ry, p.rz}, p.scale)));
      }
    } else if (!base.model_path.empty()) {
      add(base.model_path, xf);
    }
  }
  if (!out.interior && out.grid) add_land(environment, cell, out.grid->first, out.grid->second, out);
  return out;
}

Bounds cell_bounds(const CellSoup& soup) {
  if (!soup.interior && soup.grid) {
    const float x = static_cast<float>(soup.grid->first) * k_cell_world_units_f32;
    const float y = static_cast<float>(soup.grid->second) * k_cell_world_units_f32;
    return {{x, y, 0.0f}, {x + k_cell_world_units_f32, y + k_cell_world_units_f32, 0.0f}};
  }
  return bounds_of(soup.triangles);
}

}  // namespace fo4::navmesh
