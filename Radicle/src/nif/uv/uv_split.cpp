#include "fo4/nif/structure.hpp"
#include <algorithm>
#include <cstdint>
#include <numeric>
#include <unordered_map>
#include <unordered_set>
#include <cmath>
#include <limits>
#include <utility>

namespace fo4::nif::uv {

namespace {

std::uint64_t edge_key(std::uint32_t a, std::uint32_t b) {
  const std::uint32_t lo = std::min(a, b), hi = std::max(a, b);
  return (static_cast<std::uint64_t>(lo) << 32) | hi;
}

}

std::vector<IndexPair> seams_in_selection(Indices tris, Indices selection, Indices hidden) {
  const std::unordered_set<std::uint32_t> chosen(selection.begin(), selection.end());
  const std::size_t count = tris.size() / 3;
  std::vector<bool> is_hidden(count, false);
  for (const std::uint32_t h : hidden) {
    if (h < count) is_hidden[h] = true;
  }
  std::unordered_set<std::uint64_t> seen;
  std::vector<IndexPair> out;
  for (std::size_t t = 0; t < count; ++t) {
    if (is_hidden[t]) continue;
    for (std::size_t k = 0; k < 3; ++k) {
      const std::uint32_t a = tris[3 * t + k], b = tris[3 * t + ((k + 1) % 3)];
      if (a == b || !chosen.contains(a) || !chosen.contains(b)) continue;
      if (seen.insert(edge_key(a, b)).second) out.push_back({std::min(a, b), std::max(a, b)});
    }
  }
  return out;
}

SplitPlan split_plan(std::size_t vertex_count, Indices tris, std::span<const IndexPair> seams) {
  SplitPlan plan;
  plan.tris.assign(tris.begin(), tris.end());
  const std::size_t count = tris.size() / 3;
  std::unordered_set<std::uint64_t> seam_keys;
  for (const IndexPair& s : seams) seam_keys.insert(edge_key(s.first, s.second));
  std::vector<std::vector<std::uint32_t>> incident(vertex_count);
  std::unordered_map<std::uint64_t, std::vector<std::uint32_t>> edge_tris;
  std::vector<bool> seam_verts(vertex_count, false);
  for (std::size_t t = 0; t < count; ++t) {
    const std::uint32_t a = tris[3 * t], b = tris[3 * t + 1], c = tris[3 * t + 2];
    if (a >= vertex_count || b >= vertex_count || c >= vertex_count) continue;
    const auto tri = static_cast<std::uint32_t>(t);
    if (a != b) incident[a].push_back(tri);
    if (b != c) incident[b].push_back(tri);
    if (c != a) incident[c].push_back(tri);
    for (const IndexPair& e : {IndexPair{a, b}, IndexPair{b, c}, IndexPair{c, a}}) {
      if (e.first == e.second) continue;
      const std::uint64_t key = edge_key(e.first, e.second);
      if (seam_keys.contains(key)) {
        seam_verts[e.first] = true;
        seam_verts[e.second] = true;
      }
      edge_tris[key].push_back(tri);
    }
  }
  for (std::size_t v = 0; v < vertex_count; ++v) {
    const auto& list = incident[v];
    if (list.size() < 2 || !seam_verts[v]) continue;
    const auto vertex = static_cast<std::uint32_t>(v);
    std::unordered_map<std::uint32_t, std::size_t> pos;
    for (std::size_t i = 0; i < list.size(); ++i) pos[list[i]] = i;
    std::vector<std::size_t> parent(list.size());
    std::iota(parent.begin(), parent.end(), std::size_t{0});
    const auto find = [&](std::size_t start) {
      std::size_t i = start;
      while (parent[i] != i) {
        parent[i] = parent[parent[i]];
        i = parent[i];
      }
      return i;
    };
    const auto join = [&](std::size_t p, std::size_t q) {
      const std::size_t ra = find(p), rb = find(q);
      if (ra != rb) parent[rb] = ra;
    };
    for (const std::uint32_t t : list) {
      for (std::size_t k = 0; k < 3; ++k) {
        const std::uint32_t a = tris[3 * t + k], b = tris[3 * t + ((k + 1) % 3)];
        if (a != vertex && b != vertex) continue;
        const std::uint32_t other = a == vertex ? b : a;
        if (other == vertex) continue;
        const std::uint64_t key = edge_key(vertex, other);
        if (seam_keys.contains(key)) continue;
        const auto shared = edge_tris.find(key);
        if (shared == edge_tris.end()) continue;
        for (const std::uint32_t s : shared->second) {
          if (s == t) continue;
          const auto from = pos.find(t), to = pos.find(s);
          if (from != pos.end() && to != pos.end()) join(from->second, to->second);
        }
      }
    }
    std::unordered_map<std::size_t, std::uint32_t> target;
    for (std::size_t i = 0; i < list.size(); ++i) {
      const std::uint32_t t = list[i];
      const std::size_t root = find(i);
      auto slot = target.find(root);
      if (slot == target.end()) {
        const std::uint32_t to = target.empty() ? vertex : static_cast<std::uint32_t>(vertex_count + plan.sources.size());
        if (to != vertex) plan.sources.push_back(vertex);
        slot = target.emplace(root, to).first;
      }
      for (std::size_t k = 0; k < 3; ++k) {
        if (tris[3 * t + k] == vertex) plan.tris[3 * t + k] = slot->second;
      }
    }
  }
  return plan;
}

}

// --- uv_math.cpp ---
namespace fo4::nif::uv {

namespace {

double middle(std::vector<double> xs) {
  std::sort(xs.begin(), xs.end(), [](double a, double b) { return std::isnan(b) ? !std::isnan(a) : a < b; });
  const std::size_t m = xs.size() >> 1;
  return xs.size() % 2 ? xs[m] : (xs[m - 1] + xs[m]) / 2;
}

std::vector<std::size_t> valid_selection(Floats uvs, Indices selection) {
  std::vector<std::size_t> out;
  const std::size_t n = uvs.size() >> 1;
  for (const std::uint32_t i : selection) {
    if (i < n) out.push_back(i);
  }
  std::sort(out.begin(), out.end());
  out.erase(std::unique(out.begin(), out.end()), out.end());
  return out;
}

}

std::vector<std::uint32_t> islands(std::size_t vertex_count, Indices tris) {
  std::vector<std::size_t> parent(vertex_count);
  for (std::size_t i = 0; i < vertex_count; ++i) parent[i] = i;
  const auto root = [&](std::size_t start) {
    std::size_t i = start;
    while (parent[i] != i) {
      parent[i] = parent[parent[i]];
      i = parent[i];
    }
    return i;
  };
  for (std::size_t t = 0; t + 2 < tris.size(); t += 3) {
    const std::size_t a = tris[t], b = tris[t + 1], c = tris[t + 2];
    if (a >= vertex_count || b >= vertex_count || c >= vertex_count) continue;
    parent[root(a)] = root(b);
    parent[root(b)] = root(c);
  }
  std::unordered_map<std::size_t, std::uint32_t> ids;
  std::vector<std::uint32_t> out(vertex_count);
  for (std::size_t i = 0; i < vertex_count; ++i) {
    const auto inserted = ids.try_emplace(root(i), static_cast<std::uint32_t>(ids.size()));
    out[i] = inserted.first->second;
  }
  return out;
}

std::optional<Box> bounds(Floats uvs, Indices selection) {
  const auto sel = valid_selection(uvs, selection);
  if (sel.empty()) return std::nullopt;
  Box box{std::numeric_limits<double>::infinity(), std::numeric_limits<double>::infinity(),
          -std::numeric_limits<double>::infinity(), -std::numeric_limits<double>::infinity()};
  for (const std::size_t i : sel) {
    const double u = uvs[2 * i], v = uvs[2 * i + 1];
    box.min_u = std::min(box.min_u, u);
    box.min_v = std::min(box.min_v, v);
    box.max_u = std::max(box.max_u, u);
    box.max_v = std::max(box.max_v, v);
  }
  return box;
}

std::optional<Point> median(Floats uvs, Indices selection) {
  const auto sel = valid_selection(uvs, selection);
  if (sel.empty()) return std::nullopt;
  std::vector<double> us, vs;
  for (const std::size_t i : sel) {
    us.push_back(uvs[2 * i]);
    vs.push_back(uvs[2 * i + 1]);
  }
  return Point{middle(us), middle(vs)};
}

Point resolve_pivot(Floats uvs, Indices selection, PivotMode mode) {
  if (mode == PivotMode::tile) return {0.5, 0.5};
  if (mode == PivotMode::median) return median(uvs, selection).value_or(Point{0.5, 0.5});
  const auto box = bounds(uvs, selection);
  return box ? Point{(box->min_u + box->max_u) / 2, (box->min_v + box->max_v) / 2} : Point{0.5, 0.5};
}

std::vector<float> transform_sel(Floats uvs, Indices selection, const Xform& xform) {
  std::vector<float> out(uvs.begin(), uvs.end());
  const double c = std::cos(xform.rot_rad), s = std::sin(xform.rot_rad);
  for (const std::size_t i : valid_selection(uvs, selection)) {
    const double dx = (static_cast<double>(uvs[2 * i]) - xform.pivot.u) * xform.sx;
    const double dy = (static_cast<double>(uvs[2 * i + 1]) - xform.pivot.v) * xform.sy;
    out[2 * i] = static_cast<float>(xform.pivot.u + dx * c - dy * s + xform.tx);
    out[2 * i + 1] = static_cast<float>(xform.pivot.v + dx * s + dy * c + xform.ty);
  }
  return out;
}

bool point_in_box(double u, double v, const Box& box) {
  return u >= box.min_u && u <= box.max_u && v >= box.min_v && v <= box.max_v;
}

std::int64_t pick_nearest(Floats uvs, double u, double v, double max_dist) {
  std::int64_t best = -1;
  double best_d = max_dist * max_dist;
  for (std::size_t i = 0; 2 * i + 1 < uvs.size(); ++i) {
    const double du = static_cast<double>(uvs[2 * i]) - u, dv = static_cast<double>(uvs[2 * i + 1]) - v;
    const double d = du * du + dv * dv;
    if (d <= best_d) {
      best = static_cast<std::int64_t>(i);
      best_d = d;
    }
  }
  return best;
}

View frame_view(Floats uvs, double width, double height) {
  std::vector<std::uint32_t> all(uvs.size() >> 1);
  for (std::size_t i = 0; i < all.size(); ++i) all[i] = static_cast<std::uint32_t>(i);
  const Box box = bounds(uvs, all).value_or(Box{0, 0, 1, 1});
  const double min_u = std::min(box.min_u, 0.0), max_u = std::max(box.max_u, 1.0);
  const double min_v = std::min(box.min_v, 0.0), max_v = std::max(box.max_v, 1.0);
  const double scale = 0.9 * std::min(width / (max_u - min_u), height / (max_v - min_v));
  return {scale, width / 2 - ((min_u + max_u) / 2) * scale, height / 2 - ((min_v + max_v) / 2) * scale};
}

}

// --- uv_project.cpp ---
namespace fo4::nif::uv {

namespace {

using detail::tri_count;
using detail::tri_ok;
using Vec3 = std::array<double, 3>;

constexpr double k_cancel_ratio = 1e-3;

std::optional<Vec3> unit(const Vec3& v) {
  const double len = std::hypot(v[0], v[1], v[2]);
  if (len > 1e-12 && std::isfinite(len)) return Vec3{v[0] / len, v[1] / len, v[2] / len};
  return std::nullopt;
}

double dot(const Vec3& a, const Vec3& b) { return a[0] * b[0] + a[1] * b[1] + a[2] * b[2]; }

Vec3 point(Floats verts, std::size_t i) { return {verts[3 * i], verts[3 * i + 1], verts[3 * i + 2]}; }

Vec3 cross(const Vec3& a, const Vec3& b) {
  return {a[1] * b[2] - a[2] * b[1], a[2] * b[0] - a[0] * b[2], a[0] * b[1] - a[1] * b[0]};
}

std::optional<Vec3> face_normal(Floats verts, std::size_t a, std::size_t b, std::size_t c) {
  const Vec3 pa = point(verts, a), pb = point(verts, b), pc = point(verts, c);
  const Vec3 n = cross({pb[0] - pa[0], pb[1] - pa[1], pb[2] - pa[2]}, {pc[0] - pa[0], pc[1] - pa[1], pc[2] - pa[2]});
  if (!std::isfinite(n[0] + n[1] + n[2])) return std::nullopt;
  return n;
}

struct Basis {
  Vec3 u{};
  Vec3 v{};
};

std::optional<Basis> basis_for(Floats verts, Indices tris, Indices ids, std::uint32_t island, std::size_t n, const Vec3& normal) {
  double best_len = 0;
  std::optional<Vec3> best_dir;
  for (std::size_t t = 0; t < tri_count(tris); ++t) {
    if (!tri_ok(tris, t, n) || ids[tris[3 * t]] != island) continue;
    for (std::size_t k = 0; k < 3; ++k) {
      const std::size_t a = tris[3 * t + k], b = tris[3 * t + ((k + 1) % 3)];
      const double dx = static_cast<double>(verts[3 * b]) - verts[3 * a];
      const double dy = static_cast<double>(verts[3 * b + 1]) - verts[3 * a + 1];
      const double dz = static_cast<double>(verts[3 * b + 2]) - verts[3 * a + 2];
      const double len = std::hypot(dx, dy, dz);
      if (len <= best_len || len <= 1e-12) continue;
      const Vec3 d{dx / len, dy / len, dz / len};
      if (std::abs(dot(d, normal)) > 0.9) continue;
      best_len = len;
      best_dir = d;
    }
  }
  std::optional<Vec3> u;
  if (best_dir) {
    const double dn = dot(*best_dir, normal);
    u = unit({(*best_dir)[0] - normal[0] * dn, (*best_dir)[1] - normal[1] * dn, (*best_dir)[2] - normal[2] * dn});
  }
  if (!u) {
    const Vec3 helper = std::abs(normal[2]) < 0.9 ? Vec3{0, 0, 1} : Vec3{0, 1, 0};
    u = unit({helper[1] * normal[2] - helper[2] * normal[1], helper[2] * normal[0] - helper[0] * normal[2],
              helper[0] * normal[1] - helper[1] * normal[0]});
  }
  if (!u) return std::nullopt;
  const Vec3 v = cross(normal, *u);
  if (!std::isfinite(v[0] + v[1] + v[2])) return std::nullopt;
  return Basis{*u, v};
}

}

std::map<std::uint32_t, Plane> island_planes(Floats verts, Indices tris, Indices ids, Indices selection) {
  const std::size_t n = std::min(verts.size() / 3, ids.size());
  std::unordered_set<std::uint32_t> keep;
  for (const std::uint32_t i : selection) {
    if (i < n) keep.insert(ids[i]);
  }
  std::unordered_map<std::uint32_t, Vec3> sums;
  std::unordered_map<std::uint32_t, double> abs_sums;
  std::unordered_map<std::uint32_t, std::array<double, 4>> centroids;
  for (std::size_t i = 0; i < n; ++i) {
    if (!keep.contains(ids[i])) continue;
    auto& c = centroids[ids[i]];
    c[0] += verts[3 * i];
    c[1] += verts[3 * i + 1];
    c[2] += verts[3 * i + 2];
    c[3] += 1;
  }
  for (std::size_t t = 0; t < tri_count(tris); ++t) {
    if (!tri_ok(tris, t, n)) continue;
    const std::uint32_t island = ids[tris[3 * t]];
    if (!keep.contains(island)) continue;
    const auto fn = face_normal(verts, tris[3 * t], tris[3 * t + 1], tris[3 * t + 2]);
    if (!fn) continue;
    auto& sum = sums[island];
    sum[0] += (*fn)[0];
    sum[1] += (*fn)[1];
    sum[2] += (*fn)[2];
    abs_sums[island] += std::hypot((*fn)[0], (*fn)[1], (*fn)[2]);
  }
  std::map<std::uint32_t, Plane> planes;
  for (const auto& [island, sum] : sums) {
    const double abs_sum = abs_sums[island];
    if (!(std::hypot(sum[0], sum[1], sum[2]) > k_cancel_ratio * abs_sum)) continue;
    const auto normal = unit(sum);
    const auto found = centroids.find(island);
    if (!normal || found == centroids.end() || found->second[3] == 0) continue;
    const auto basis = basis_for(verts, tris, ids, island, n, *normal);
    if (!basis) continue;
    const auto& c = found->second;
    const double cu = (c[0] * basis->u[0] + c[1] * basis->u[1] + c[2] * basis->u[2]) / c[3];
    const double cv = (c[0] * basis->v[0] + c[1] * basis->v[1] + c[2] * basis->v[2]) / c[3];
    if (!std::isfinite(cu) || !std::isfinite(cv)) continue;
    planes[island] = Plane{basis->u, basis->v, cu, cv};
  }
  return planes;
}

ProjectResult smart_project(Floats uvs, Floats verts, Indices tris, Indices ids, Indices selection, double margin) {
  std::vector<float> out(uvs.begin(), uvs.end());
  const std::size_t n = std::min({uvs.size() >> 1, verts.size() / 3, ids.size()});
  std::unordered_set<std::uint32_t> wanted;
  for (const std::uint32_t i : selection) {
    if (i < n) wanted.insert(ids[i]);
  }
  const auto planes = island_planes(verts, tris, ids, selection);
  std::vector<std::uint32_t> projected;
  for (std::size_t i = 0; i < n; ++i) {
    const auto found = planes.find(ids[i]);
    if (found == planes.end()) continue;
    const Plane& plane = found->second;
    const Vec3 p = point(verts, i);
    const double u = dot(p, plane.u) - plane.cu;
    const double v = dot(p, plane.v) - plane.cv;
    if (!std::isfinite(u) || !std::isfinite(v)) continue;
    out[2 * i] = static_cast<float>(u);
    out[2 * i + 1] = static_cast<float>(v);
    projected.push_back(static_cast<std::uint32_t>(i));
  }
  ProjectResult result;
  result.skipped = static_cast<std::uint32_t>(wanted.size() > planes.size() ? wanted.size() - planes.size() : 0);
  if (projected.empty()) {
    result.uvs = std::move(out);
    return result;
  }
  auto packed = pack_islands(out, ids, projected, margin);
  if (!packed) {
    result.uvs.assign(uvs.begin(), uvs.end());
    result.fits = false;
    return result;
  }
  result.uvs = std::move(*packed);
  result.projected = static_cast<std::uint32_t>(projected.size());
  return result;
}

}

// --- uv_pack.cpp ---
namespace fo4::nif::uv {

namespace {

using detail::set_comp;
using detail::tri_count;
using detail::tri_ok;

double uv_area(Floats uvs, std::size_t a, std::size_t b, std::size_t c) {
  const double ax = uvs[2 * a], ay = uvs[2 * a + 1];
  return std::abs((uvs[2 * b] - ax) * (uvs[2 * c + 1] - ay) - (uvs[2 * b + 1] - ay) * (uvs[2 * c] - ax)) / 2;
}

double area_3d(Floats verts, std::size_t a, std::size_t b, std::size_t c) {
  const double ux = static_cast<double>(verts[3 * b]) - verts[3 * a];
  const double uy = static_cast<double>(verts[3 * b + 1]) - verts[3 * a + 1];
  const double uz = static_cast<double>(verts[3 * b + 2]) - verts[3 * a + 2];
  const double vx = static_cast<double>(verts[3 * c]) - verts[3 * a];
  const double vy = static_cast<double>(verts[3 * c + 1]) - verts[3 * a + 1];
  const double vz = static_cast<double>(verts[3 * c + 2]) - verts[3 * a + 2];
  return std::hypot(uy * vz - uz * vy, uz * vx - ux * vz, ux * vy - uy * vx) / 2;
}

std::pair<double, double> tri_areas(Floats uvs, Floats verts, Indices tris, std::size_t t) {
  const std::size_t a = tris[3 * t], b = tris[3 * t + 1], c = tris[3 * t + 2];
  return {uv_area(uvs, a, b, c), area_3d(verts, a, b, c)};
}

std::unordered_set<std::uint32_t> sel_islands(Indices ids, std::size_t n, Indices selection) {
  std::unordered_set<std::uint32_t> out;
  for (const std::uint32_t i : selection) {
    if (i < n) out.insert(ids[i]);
  }
  return out;
}

struct IslandBox {
  std::uint32_t island{0};
  Box box{};
};

std::vector<IslandBox> island_boxes(Floats uvs, Indices ids, std::size_t n, const std::unordered_set<std::uint32_t>& keep) {
  std::vector<IslandBox> out;
  std::unordered_map<std::uint32_t, std::size_t> at;
  for (std::size_t i = 0; i < n; ++i) {
    if (!keep.contains(ids[i])) continue;
    const double u = uvs[2 * i], v = uvs[2 * i + 1];
    const auto slot = at.try_emplace(ids[i], out.size());
    if (slot.second) {
      out.push_back({ids[i], {u, v, u, v}});
      continue;
    }
    Box& b = out[slot.first->second].box;
    b.min_u = std::min(b.min_u, u);
    b.min_v = std::min(b.min_v, v);
    b.max_u = std::max(b.max_u, u);
    b.max_v = std::max(b.max_v, v);
  }
  return out;
}

struct Item {
  std::uint32_t island{0};
  Box box{};
  double w{0.0};
  double h{0.0};
};

using Slots = std::vector<std::pair<double, double>>;

std::optional<Slots> place(const std::vector<Item>& items, double s, double m) {
  Slots slots;
  double x = m, y = m, shelf = 0;
  for (const Item& it : items) {
    const double w = it.w * s, h = it.h * s;
    if (x + w > 1 - m) {
      x = m;
      y += shelf + m;
      shelf = 0;
    }
    if (x + w > 1 - m || y + h > 1 - m) return std::nullopt;
    slots.emplace_back(x, y);
    x += w + m;
    shelf = std::max(shelf, h);
  }
  return slots;
}

}

std::optional<std::vector<float>> pack_islands(Floats uvs, Indices ids, Indices selection, double margin) {
  std::vector<float> out(uvs.begin(), uvs.end());
  const std::size_t n = std::min(uvs.size() >> 1, ids.size());
  std::vector<Item> items;
  for (const IslandBox& ib : island_boxes(uvs, ids, n, sel_islands(ids, n, selection))) {
    const double w = ib.box.max_u - ib.box.min_u, h = ib.box.max_v - ib.box.min_v;
    if (w > 1e-12 || h > 1e-12) items.push_back({ib.island, ib.box, w, h});
  }
  std::stable_sort(items.begin(), items.end(), [](const Item& p, const Item& q) { return p.h > q.h; });
  if (items.empty()) return out;
  const double m = std::isfinite(margin) ? std::min(0.25, std::max(0.0, margin)) : 0.0;
  double max_ext = 0;
  for (const Item& it : items) max_ext = std::max(max_ext, std::max(it.w, it.h));
  double lo = 0, hi = 1 / max_ext;
  std::optional<Slots> best;
  for (int iter = 0; iter < 40; ++iter) {
    const double mid = (lo + hi) / 2;
    if (auto slots = place(items, mid, m)) {
      lo = mid;
      best = std::move(slots);
    } else {
      hi = mid;
    }
  }
  if (!best) return std::nullopt;
  std::unordered_map<std::uint32_t, std::size_t> at;
  for (std::size_t k = 0; k < items.size(); ++k) at.emplace(items[k].island, k);
  for (std::size_t i = 0; i < n; ++i) {
    const auto found = at.find(ids[i]);
    if (found == at.end()) continue;
    const Item& it = items[found->second];
    const auto& slot = (*best)[found->second];
    set_comp(out, 2 * i, slot.first + (static_cast<double>(uvs[2 * i]) - it.box.min_u) * lo);
    set_comp(out, 2 * i + 1, slot.second + (static_cast<double>(uvs[2 * i + 1]) - it.box.min_v) * lo);
  }
  return out;
}

std::vector<float> average_island_scale(Floats uvs, Floats verts, Indices tris, Indices ids, Indices selection) {
  std::vector<float> out(uvs.begin(), uvs.end());
  const std::size_t n = std::min({uvs.size() >> 1, verts.size() / 3, ids.size()});
  const auto boxes = island_boxes(uvs, ids, n, sel_islands(ids, n, selection));
  std::unordered_set<std::uint32_t> kept;
  for (const IslandBox& ib : boxes) kept.insert(ib.island);
  std::unordered_map<std::uint32_t, std::pair<double, double>> area;
  for (std::size_t t = 0; t < tri_count(tris); ++t) {
    if (!tri_ok(tris, t, n)) continue;
    const std::uint32_t isl = ids[tris[3 * t]];
    if (!kept.contains(isl)) continue;
    const auto [uv, a3] = tri_areas(uvs, verts, tris, t);
    auto& sum = area[isl];
    sum.first += uv;
    sum.second += a3;
  }
  struct Valid {
    std::uint32_t island;
    double r, a3, cu, cv;
  };
  std::vector<Valid> valid;
  for (const IslandBox& ib : boxes) {
    const auto found = area.find(ib.island);
    const double uv = found == area.end() ? 0.0 : found->second.first;
    const double a3 = found == area.end() ? 0.0 : found->second.second;
    if (uv > 1e-12 && a3 > 1e-12) {
      valid.push_back({ib.island, std::sqrt(uv / a3), a3, (ib.box.min_u + ib.box.max_u) / 2, (ib.box.min_v + ib.box.max_v) / 2});
    }
  }
  if (valid.size() < 2) return out;
  double weighted = 0, total = 0;
  for (const Valid& v : valid) {
    weighted += v.a3 * v.r;
    total += v.a3;
  }
  const double target = weighted / total;
  if (!std::isfinite(target) || target <= 0) return out;
  const auto clamp_scale = [](double k) { return std::isfinite(k) ? std::min(1000.0, std::max(0.001, k)) : 1.0; };
  std::unordered_map<std::uint32_t, Valid> fix;
  for (const Valid& v : valid) fix.emplace(v.island, v);
  for (std::size_t i = 0; i < n; ++i) {
    const auto found = fix.find(ids[i]);
    if (found == fix.end()) continue;
    const Valid& v = found->second;
    const double k = clamp_scale(target / v.r);
    set_comp(out, 2 * i, v.cu + (static_cast<double>(uvs[2 * i]) - v.cu) * k);
    set_comp(out, 2 * i + 1, v.cv + (static_cast<double>(uvs[2 * i + 1]) - v.cv) * k);
  }
  return out;
}

std::vector<float> tri_stretch(Floats uvs, Floats verts, Indices tris) {
  const std::size_t n = std::min(uvs.size() >> 1, verts.size() / 3);
  std::vector<std::pair<double, double>> areas(tri_count(tris), {0.0, 0.0});
  for (std::size_t t = 0; t < areas.size(); ++t) {
    if (tri_ok(tris, t, n)) areas[t] = tri_areas(uvs, verts, tris, t);
  }
  const auto good = [](const std::pair<double, double>& p) { return p.first > 1e-12 && p.second > 1e-12; };
  double uv_sum = 0, a3_sum = 0;
  for (const auto& p : areas) {
    if (good(p)) {
      uv_sum += p.first;
      a3_sum += p.second;
    }
  }
  const double m = uv_sum / a3_sum;
  const double ln4 = std::log(4.0);
  std::vector<float> out(areas.size());
  for (std::size_t t = 0; t < areas.size(); ++t) {
    out[t] = good(areas[t]) ? static_cast<float>(std::min(1.0, std::abs(std::log(areas[t].first / areas[t].second / m)) / ln4)) : 0.0f;
  }
  return out;
}

}
