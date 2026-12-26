#include "fo4/navmesh/mesh.hpp"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <numeric>
#include <tuple>
#include <utility>
#include <unordered_map>

namespace fo4::navmesh {
namespace {

constexpr std::size_t k_grid_header_bytes = 36;
constexpr std::uint32_t k_max_divisor = 12;
constexpr float k_overlap_z = 12.0f;

class Reader {
 public:
  explicit Reader(std::span<const std::byte> data) : data_(data) {}
  bool raw(void* out, std::size_t bytes) {
    if (bytes > data_.size() - at_) return false;
    if (bytes != 0) std::memcpy(out, data_.data() + at_, bytes);
    at_ += bytes;
    return true;
  }
  template <class T>
  bool get(T& out) {
    return raw(&out, sizeof(T));
  }
  std::size_t left() const { return data_.size() - at_; }

 private:
  std::span<const std::byte> data_;
  std::size_t at_{0};
};

template <class T>
void put(std::vector<std::byte>& out, const T& value) {
  const auto* begin = reinterpret_cast<const std::byte*>(&value);
  out.insert(out.end(), begin, begin + sizeof(T));
}

struct Grid {
  std::uint32_t divisor{0};
  float max_x{0.0f};
  float max_y{0.0f};
  Vertex min{};
  Vertex max{};
  std::vector<std::vector<std::uint16_t>> cells;
};

std::uint32_t divisor_for(std::size_t triangles) {
  if (triangles == 0) return 0;
  if (triangles <= 16) return 1;
  if (triangles < 50) return 2;
  return std::min<std::uint32_t>(k_max_divisor, static_cast<std::uint32_t>(triangles / 50 + 2));
}

bool in_range(const Mesh& mesh, const Triangle& tri) {
  return tri.v[0] < mesh.vertices.size() && tri.v[1] < mesh.vertices.size() && tri.v[2] < mesh.vertices.size();
}

Grid build_grid(const Mesh& mesh) {
  Grid grid;
  if (mesh.triangles.empty() || mesh.vertices.empty()) return grid;
  grid.divisor = divisor_for(mesh.triangles.size());
  grid.min = grid.max = mesh.vertices.front();
  for (const auto& v : mesh.vertices) {
    for (std::size_t a = 0; a < 3; ++a) {
      grid.min[a] = std::min(grid.min[a], v[a]);
      grid.max[a] = std::max(grid.max[a], v[a]);
    }
  }
  const auto div = static_cast<int>(grid.divisor);
  grid.max_x = (grid.max[0] - grid.min[0]) / static_cast<float>(div);
  grid.max_y = (grid.max[1] - grid.min[1]) / static_cast<float>(div);
  grid.cells.resize(static_cast<std::size_t>(div) * div);
  const auto index = [&](float value, float low, float width) {
    if (!(width > 0.0f)) return 0;
    return std::clamp(static_cast<int>(std::floor((value - low) / width)), 0, div - 1);
  };
  for (std::size_t t = 0; t < mesh.triangles.size(); ++t) {
    const auto& tri = mesh.triangles[t];
    if (!in_range(mesh, tri)) continue;
    const auto& p0 = mesh.vertices[tri.v[0]];
    const auto& p1 = mesh.vertices[tri.v[1]];
    const auto& p2 = mesh.vertices[tri.v[2]];
    const float lo_x = std::min({p0[0], p1[0], p2[0]}), hi_x = std::max({p0[0], p1[0], p2[0]});
    const float lo_y = std::min({p0[1], p1[1], p2[1]}), hi_y = std::max({p0[1], p1[1], p2[1]});
    const int x0 = index(lo_x, grid.min[0], grid.max_x), x1 = index(hi_x, grid.min[0], grid.max_x);
    const int y0 = index(lo_y, grid.min[1], grid.max_y), y1 = index(hi_y, grid.min[1], grid.max_y);
    for (int cy = y0; cy <= y1; ++cy) {
      for (int cx = x0; cx <= x1; ++cx) {
        grid.cells[static_cast<std::size_t>(cy) * div + cx].push_back(static_cast<std::uint16_t>(t));
      }
    }
  }
  return grid;
}

float cross_z(const Vertex& a, const Vertex& b, const Vertex& c) {
  return (b[0] - a[0]) * (c[1] - a[1]) - (b[1] - a[1]) * (c[0] - a[0]);
}

std::uint32_t edge_key(std::uint16_t from, std::uint16_t to) {
  return (static_cast<std::uint32_t>(from) << 16) | to;
}

bool is_extra(const Triangle& tri, std::size_t slot) { return ((tri.flags >> slot) & 1u) != 0; }

bool open_edge(const Mesh& mesh, const Triangle& tri, std::size_t slot) {
  if (!is_extra(tri, slot)) return tri.edge[slot] == -1;
  const auto index = tri.edge[slot];
  return index >= 0 && static_cast<std::size_t>(index) < mesh.links.size() && mesh.links[static_cast<std::size_t>(index)].type == 0;
}

std::int64_t quantise(float value) { return static_cast<std::int64_t>(std::llround(value * 2.0f)); }

std::uint64_t xy_key(const Vertex& p) {
  return (static_cast<std::uint64_t>(quantise(p[0]) & 0xFFFFFFFF) << 32) | static_cast<std::uint64_t>(quantise(p[1]) & 0xFFFFFFFF);
}

bool separated(const std::array<Vertex, 3>& a, const std::array<Vertex, 3>& b) {
  for (const auto* tri : {&a, &b}) {
    for (std::size_t i = 0; i < 3; ++i) {
      const auto& p = (*tri)[i];
      const auto& q = (*tri)[(i + 1) % 3];
      float nx = -(q[1] - p[1]);
      float ny = q[0] - p[0];
      const float len = std::sqrt(nx * nx + ny * ny);
      if (len < 1e-6f) continue;
      nx /= len;
      ny /= len;
      const auto extent = [&](const std::array<Vertex, 3>& t) {
        const float d[3] = {t[0][0] * nx + t[0][1] * ny, t[1][0] * nx + t[1][1] * ny, t[2][0] * nx + t[2][1] * ny};
        return std::pair{std::min({d[0], d[1], d[2]}), std::max({d[0], d[1], d[2]})};
      };
      const auto [a_lo, a_hi] = extent(a);
      const auto [b_lo, b_hi] = extent(b);
      if (a_hi <= b_lo + 0.05f || b_hi <= a_lo + 0.05f) return true;
    }
  }
  return false;
}

Vertex centroid(const std::array<Vertex, 3>& p) {
  return {(p[0][0] + p[1][0] + p[2][0]) / 3.0f, (p[0][1] + p[1][1] + p[2][1]) / 3.0f, (p[0][2] + p[1][2] + p[2][2]) / 3.0f};
}

float plane_z(const std::array<Vertex, 3>& tri, float x, float y, bool& ok) {
  const float nx = (tri[1][1] - tri[0][1]) * (tri[2][2] - tri[0][2]) - (tri[1][2] - tri[0][2]) * (tri[2][1] - tri[0][1]);
  const float ny = (tri[1][2] - tri[0][2]) * (tri[2][0] - tri[0][0]) - (tri[1][0] - tri[0][0]) * (tri[2][2] - tri[0][2]);
  const float nz = cross_z(tri[0], tri[1], tri[2]);
  ok = std::fabs(nz) > 1e-6f;
  if (!ok) return 0.0f;
  return tri[0][2] - (nx * (x - tri[0][0]) + ny * (y - tri[0][1])) / nz;
}

}  // namespace

constexpr auto vertex_fields = [](auto& v, auto&& f) { f(v[0]), f(v[1]), f(v[2]); };
constexpr auto triangle_fields = [](auto& t, auto&& f) {
  for (auto& i : t.v) f(i);
  for (auto& e : t.edge) f(e);
  f(t.clearance), f(t.traversal), f(t.flags);
};
constexpr auto link_fields = [](auto& l, auto&& f) { f(l.type), f(l.navmesh), f(l.triangle), f(l.edge); };
constexpr auto door_fields = [](auto& d, auto&& f) { f(d.triangle), f(d.crc), f(d.door); };
constexpr auto cover_fields = [](auto& c, auto&& f) {
  f(c.v[0]), f(c.v[1]);
  for (auto& b : c.data) f(b);
};
constexpr auto map_fields = [](auto& c, auto&& f) { f(c.key), f(c.cover); };
constexpr auto waypoint_fields = [](auto& w, auto&& f) {
  for (auto& b : w) f(b);
};

std::optional<Mesh> parse(std::span<const std::byte> data, std::string* error) {
  const auto fail = [&](const char* message) -> std::optional<Mesh> {
    if (error != nullptr) *error = message;
    return std::nullopt;
  };
  Reader r(data);
  Mesh m;
  if (!r.get(m.version) || !r.get(m.magic) || !r.get(m.parent_world) || !r.get(m.parent)) return fail("truncated NVNM header");
  if (m.version != 15) return fail("unsupported NVNM version");
  bool good = true;
  const auto rd = [&](auto& value) { good = good && r.get(value); };
  const auto table = [&](auto& rows, std::size_t stride, auto fields) {
    std::uint32_t c = 0;
    if (!r.get(c) || c > r.left() / stride) return false;
    rows.resize(c);
    for (auto& row : rows) fields(row, rd);
    return good;
  };
  if (!table(m.vertices, 12, vertex_fields)) return fail("truncated NVNM vertices");
  if (!table(m.triangles, 21, triangle_fields)) return fail("truncated NVNM triangles");
  if (!table(m.links, 11, link_fields)) return fail("truncated NVNM edge links");
  if (!table(m.doors, 10, door_fields)) return fail("truncated NVNM door links");
  if (!table(m.covers, 8, cover_fields)) return fail("truncated NVNM covers");
  if (!table(m.cover_map, 4, map_fields)) return fail("truncated NVNM cover map");
  if (!table(m.waypoints, 18, waypoint_fields)) return fail("truncated NVNM waypoints");
  std::uint32_t divisor = 0;
  std::array<std::byte, k_grid_header_bytes - 4> grid_rest{};
  if (!r.get(divisor) || !r.raw(grid_rest.data(), grid_rest.size())) return fail("truncated NVNM grid header");
  if (divisor > 4096) return fail("NVNM grid divisor out of range");
  const std::size_t cells = static_cast<std::size_t>(divisor) * divisor;
  for (std::size_t c = 0; c < cells; ++c) {
    std::uint32_t k = 0;
    if (!r.get(k) || k > r.left() / 2) return fail("truncated NVNM grid cells");
    std::vector<std::uint16_t> skip(k);
    if (k != 0 && !r.raw(skip.data(), k * 2)) return fail("truncated NVNM grid cells");
  }
  if (r.left() != 0) return fail("trailing NVNM bytes");
  return m;
}

std::vector<std::byte> serialize(const Mesh& mesh) {
  std::vector<std::byte> out;
  const auto wr = [&](const auto& value) { put(out, value); };
  const auto table = [&](const auto& rows, auto fields) {
    put(out, static_cast<std::uint32_t>(rows.size()));
    for (const auto& row : rows) fields(row, wr);
  };
  wr(mesh.version), wr(mesh.magic), wr(mesh.parent_world), wr(mesh.parent);
  table(mesh.vertices, vertex_fields);
  put(out, static_cast<std::uint32_t>(mesh.triangles.size()));
  for (auto t : mesh.triangles) {
    t.flags &= ~k_flag_overlapping;
    triangle_fields(t, wr);
  }
  table(mesh.links, link_fields);
  table(mesh.doors, door_fields);
  table(mesh.covers, cover_fields);
  table(mesh.cover_map, map_fields);
  table(mesh.waypoints, waypoint_fields);
  const auto grid = build_grid(mesh);
  wr(grid.divisor), wr(grid.max_x), wr(grid.max_y);
  vertex_fields(grid.min, wr);
  vertex_fields(grid.max, wr);
  for (const auto& cell : grid.cells) {
    put(out, static_cast<std::uint32_t>(cell.size()));
    for (const auto i : cell) put(out, i);
  }
  return out;
}

void relink(Mesh& mesh) {
  std::unordered_map<std::uint32_t, std::int32_t> by_edge;
  by_edge.reserve(mesh.triangles.size() * 3);
  for (std::size_t t = 0; t < mesh.triangles.size(); ++t) {
    const auto& tri = mesh.triangles[t];
    for (std::size_t s = 0; s < 3; ++s) {
      if (is_extra(tri, s)) continue;
      by_edge.emplace(edge_key(tri.v[s], tri.v[(s + 1) % 3]), static_cast<std::int32_t>(t));
    }
  }
  for (auto& tri : mesh.triangles) {
    for (std::size_t s = 0; s < 3; ++s) {
      if (is_extra(tri, s)) continue;
      const auto found = by_edge.find(edge_key(tri.v[(s + 1) % 3], tri.v[s]));
      tri.edge[s] = found == by_edge.end() ? static_cast<std::int16_t>(-1) : static_cast<std::int16_t>(found->second);
    }
  }
}

bool same_topology(const Mesh& mesh, std::span<const Triangle> triangles) {
  return std::equal(mesh.triangles.begin(), mesh.triangles.end(), triangles.begin(), triangles.end(),
                    [](const Triangle& a, const Triangle& b) { return a.v == b.v; });
}

std::optional<std::string> validate(std::span<const Vertex> vertices, std::span<const Triangle> triangles) {
  if (vertices.size() > k_max_vertices) return "navmesh vertex count is limited to 65535";
  if (triangles.size() > k_max_triangles) return "navmesh triangle count is limited to 32767";
  for (const auto& v : vertices) {
    if (!std::isfinite(v[0]) || !std::isfinite(v[1]) || !std::isfinite(v[2])) return "navmesh vertex is not finite";
  }
  for (const auto& t : triangles) {
    if (std::any_of(t.v.begin(), t.v.end(), [&](std::uint16_t i) { return i >= vertices.size(); })) {
      return "navmesh triangle references a missing vertex";
    }
  }
  return std::nullopt;
}

void replace_geometry(Mesh& mesh, std::vector<Vertex> vertices, std::vector<Triangle> triangles) {
  constexpr std::uint32_t keep = k_flag_extra_edge_mask | k_flag_cover_mask | k_flag_door;
  if (same_topology(mesh, triangles)) {
    for (std::size_t i = 0; i < triangles.size(); ++i) {
      const auto& old = mesh.triangles[i];
      triangles[i].flags = (triangles[i].flags & ~(keep | k_flag_overlapping)) | (old.flags & keep);
      triangles[i].edge = old.edge;
    }
  } else {
    mesh.links.clear();
    mesh.doors.clear();
    mesh.covers.clear();
    mesh.cover_map.clear();
    mesh.waypoints.clear();
    for (auto& t : triangles) {
      t.flags &= ~(keep | k_flag_overlapping);
      t.edge = {-1, -1, -1};
    }
  }
  mesh.vertices = std::move(vertices);
  mesh.triangles = std::move(triangles);
  relink(mesh);
}

std::size_t find_cover(Mesh& mesh) {
  mesh.covers.clear();
  mesh.cover_map.clear();
  struct Boundary { std::size_t tri, slot; };
  std::vector<Boundary> bounds;
  std::unordered_map<std::uint16_t, std::vector<std::size_t>> by_end;
  for (std::size_t t = 0; t < mesh.triangles.size(); ++t) {
    auto& tri = mesh.triangles[t];
    tri.flags &= ~k_flag_cover_mask;
    if (t * 4 + 3 > 0xFFFF) continue;
    for (std::size_t s = 0; s < 3; ++s) {
      if (tri.edge[s] != -1 || is_extra(tri, s)) continue;
      by_end[tri.v[(s + 1) % 3]].push_back(bounds.size());
      bounds.push_back({t, s});
    }
  }
  std::vector<bool> done(bounds.size(), false);
  for (std::size_t start = 0; start < bounds.size() && mesh.covers.size() < 0xFFFF; ++start) {
    if (done[start]) continue;
    bool first = true;
    auto cur = start;
    while (mesh.covers.size() < 0xFFFF) {
      done[cur] = true;
      auto& tri = mesh.triangles[bounds[cur].tri];
      const auto s = bounds[cur].slot;
      Cover cover;
      cover.v = {tri.v[(s + 1) % 3], tri.v[s]};
      cover.data[3] = first ? 128 : 0;
      first = false;
      mesh.cover_map.push_back({static_cast<std::uint16_t>(bounds[cur].tri * 4 + s), static_cast<std::uint16_t>(mesh.covers.size())});
      mesh.covers.push_back(cover);
      tri.flags |= 1u << (16 + s);
      const auto next = by_end.find(tri.v[s]);
      if (next == by_end.end()) break;
      const auto open = std::find_if(next->second.begin(), next->second.end(), [&](std::size_t c) { return !done[c]; });
      if (open == next->second.end()) break;
      cur = *open;
    }
  }
  return mesh.covers.size();
}

namespace {

constexpr std::uint8_t k_chain_start = 0x80u;

std::uint16_t cover_key(std::size_t triangle, std::size_t edge) {
  return static_cast<std::uint16_t>(triangle * 4 + edge);
}

std::optional<std::size_t> chained(const Mesh& mesh, std::size_t index, bool after) {
  for (std::size_t i = 0; i < mesh.covers.size(); ++i) {
    if (i != index && mesh.covers[i].v[after ? 0 : 1] == mesh.covers[index].v[after ? 1 : 0]) return i;
  }
  return std::nullopt;
}

bool has_predecessor(const Mesh& mesh, std::size_t index) { return chained(mesh, index, false).has_value(); }
std::optional<std::size_t> successor(const Mesh& mesh, std::size_t index) { return chained(mesh, index, true); }

void mark_start(Cover& cover, bool start) {
  cover.data[3] = static_cast<std::uint8_t>(start ? (cover.data[3] | k_chain_start) : (cover.data[3] & ~k_chain_start));
}

void mark_added(Mesh& mesh, std::size_t index) {
  mark_start(mesh.covers[index], !has_predecessor(mesh, index));
  for (std::size_t i = 0; i < mesh.covers.size(); ++i) {
    if (i != index && mesh.covers[i].v[0] == mesh.covers[index].v[1]) mark_start(mesh.covers[i], false);
  }
  auto at = successor(mesh, index);
  for (std::size_t steps = 0; at && steps < mesh.covers.size(); ++steps) {
    if (*at == index) {
      mark_start(mesh.covers[index], true);
      return;
    }
    if ((mesh.covers[*at].data[3] & k_chain_start) != 0) return;
    at = successor(mesh, *at);
  }
}

void remove_cover(Mesh& mesh, std::size_t index) {
  const auto end = mesh.covers[index].v[1];
  mesh.covers.erase(mesh.covers.begin() + static_cast<std::ptrdiff_t>(index));
  for (auto& row : mesh.cover_map) {
    if (row.cover > index) --row.cover;
  }
  for (std::size_t i = 0; i < mesh.covers.size(); ++i) {
    if (mesh.covers[i].v[0] != end || has_predecessor(mesh, i)) continue;
    mark_start(mesh.covers[i], true);
    auto at = successor(mesh, i);
    for (std::size_t steps = 0; at && *at != i && steps < mesh.covers.size(); ++steps) {
      mark_start(mesh.covers[*at], false);
      at = successor(mesh, *at);
    }
  }
}

}  // namespace

std::optional<std::size_t> cover_at(const Mesh& mesh, std::size_t triangle, std::size_t edge) {
  if (edge > 2 || triangle * 4 + edge > 0xFFFF) return std::nullopt;
  const auto key = cover_key(triangle, edge);
  for (const auto& row : mesh.cover_map) {
    if (row.key == key && row.cover < mesh.covers.size()) return row.cover;
  }
  return std::nullopt;
}

std::optional<std::string> edit_covers(Mesh& mesh, std::span<const CoverEdit> edits, CoverEditStats* stats) {
  for (const auto& e : edits) {
    if (e.triangle >= mesh.triangles.size()) return "cover edit names a missing triangle";
    if (e.edge > 2) return "cover edit edge must be 0, 1 or 2";
    if (e.triangle * 4u + 3u > 0xFFFFu) return "cover edit triangle is beyond the cover map range";
    const auto& tri = mesh.triangles[e.triangle];
    if (e.cover && (tri.edge[e.edge] != -1 || is_extra(tri, e.edge))) {
      return "cover edit edge is not a boundary edge";
    }
  }
  CoverEditStats local;
  Mesh work = mesh;
  for (const auto& e : edits) {
    auto& tri = work.triangles[e.triangle];
    const auto key = cover_key(e.triangle, e.edge);
    const auto existing = cover_at(work, e.triangle, e.edge);
    if (!e.cover) {
      if (!existing) continue;
      std::erase_if(work.cover_map, [key](const CoverMapRow& row) { return row.key == key; });
      const bool shared = std::any_of(work.cover_map.begin(), work.cover_map.end(),
                                      [&](const CoverMapRow& row) { return row.cover == *existing; });
      if (!shared) remove_cover(work, *existing);
      tri.flags &= ~(1u << (16 + e.edge));
      ++local.removed;
      continue;
    }
    if (existing) {
      if (e.data) {
        auto& cover = work.covers[*existing];
        const auto start = cover.data[3] & k_chain_start;
        cover.data = *e.data;
        cover.data[3] = static_cast<std::uint8_t>((cover.data[3] & ~k_chain_start) | start);
        ++local.updated;
      }
      tri.flags |= 1u << (16 + e.edge);
      continue;
    }
    if (work.covers.size() >= 0xFFFF) return "navmesh already holds the most covers it can";
    Cover cover;
    cover.v = {tri.v[(e.edge + 1) % 3], tri.v[e.edge]};
    if (e.data) cover.data = *e.data;
    cover.data[3] = static_cast<std::uint8_t>(cover.data[3] & ~k_chain_start);
    const auto index = work.covers.size();
    work.covers.push_back(cover);
    const auto pos = std::lower_bound(work.cover_map.begin(), work.cover_map.end(), key,
                                      [](const CoverMapRow& row, std::uint16_t k) { return row.key < k; });
    work.cover_map.insert(pos, {key, static_cast<std::uint16_t>(index)});
    tri.flags |= 1u << (16 + e.edge);
    mark_added(work, index);
    ++local.added;
  }
  mesh = std::move(work);
  if (stats) *stats = local;
  return std::nullopt;
}

std::size_t link_doors(Mesh& mesh, std::span<const DoorSite> doors, float max_distance) {
  mesh.doors.clear();
  for (auto& t : mesh.triangles) t.flags &= ~k_flag_door;
  std::size_t linked = 0;
  for (const auto& site : doors) {
    std::int32_t best = -1;
    float best_d = max_distance * max_distance;
    for (std::size_t t = 0; t < mesh.triangles.size(); ++t) {
      const auto& tri = mesh.triangles[t];
      if (!in_range(mesh, tri) || t > k_max_triangles) continue;
      float d = 0.0f;
      for (std::size_t a = 0; a < 3; ++a) {
        const float c = (mesh.vertices[tri.v[0]][a] + mesh.vertices[tri.v[1]][a] + mesh.vertices[tri.v[2]][a]) / 3.0f;
        d += (c - site.centre[a]) * (c - site.centre[a]);
      }
      if (d < best_d) {
        best_d = d;
        best = static_cast<std::int32_t>(t);
      }
    }
    if (best < 0) continue;
    mesh.doors.push_back({static_cast<std::int16_t>(best), k_door_crc, site.door});
    mesh.triangles[static_cast<std::size_t>(best)].flags |= k_flag_door;
    ++linked;
  }
  return linked;
}

void drop_portal_links(Mesh& mesh, std::optional<std::uint32_t> target) {
  std::vector<std::int32_t> remap(mesh.links.size(), -1);
  std::vector<EdgeLink> kept;
  for (std::size_t i = 0; i < mesh.links.size(); ++i) {
    if (mesh.links[i].type == 0 && (!target || mesh.links[i].navmesh == *target)) continue;
    remap[i] = static_cast<std::int32_t>(kept.size());
    kept.push_back(mesh.links[i]);
  }
  for (auto& tri : mesh.triangles) {
    for (std::size_t s = 0; s < 3; ++s) {
      if (!is_extra(tri, s)) continue;
      const auto index = tri.edge[s];
      if (index >= 0 && static_cast<std::size_t>(index) < remap.size() && remap[static_cast<std::size_t>(index)] >= 0) {
        tri.edge[s] = static_cast<std::int16_t>(remap[static_cast<std::size_t>(index)]);
      } else {
        tri.flags &= ~(1u << s);
        tri.edge[s] = -1;
      }
    }
  }
  mesh.links = std::move(kept);
  relink(mesh);
}

std::size_t link_borders(Mesh& mesh, std::uint32_t neighbour_id, const Mesh& neighbour, float tolerance) {
  struct Slot {
    std::size_t tri;
    std::size_t slot;
  };
  std::unordered_map<std::uint64_t, std::vector<Slot>> starts;
  for (std::size_t t = 0; t < neighbour.triangles.size(); ++t) {
    const auto& tri = neighbour.triangles[t];
    if (!in_range(neighbour, tri) || t > k_max_triangles) continue;
    for (std::size_t s = 0; s < 3; ++s) {
      if (open_edge(neighbour, tri, s)) starts[xy_key(neighbour.vertices[tri.v[s]])].push_back({t, s});
    }
  }
  std::size_t added = 0;
  for (std::size_t t = 0; t < mesh.triangles.size(); ++t) {
    auto& tri = mesh.triangles[t];
    if (!in_range(mesh, tri)) continue;
    for (std::size_t s = 0; s < 3; ++s) {
      if (tri.edge[s] != -1 || is_extra(tri, s) || mesh.links.size() >= k_max_triangles) continue;
      const auto& a = mesh.vertices[tri.v[s]];
      const auto& b = mesh.vertices[tri.v[(s + 1) % 3]];
      const auto found = starts.find(xy_key(b));
      if (found == starts.end()) continue;
      for (const auto& cand : found->second) {
        const auto& other = neighbour.triangles[cand.tri];
        const auto& c = neighbour.vertices[other.v[cand.slot]];
        const auto& d = neighbour.vertices[other.v[(cand.slot + 1) % 3]];
        if (xy_key(d) != xy_key(a) || std::fabs(c[2] - b[2]) > tolerance || std::fabs(d[2] - a[2]) > tolerance) continue;
        mesh.links.push_back({0, neighbour_id, static_cast<std::int16_t>(cand.tri), static_cast<std::uint8_t>(cand.slot)});
        tri.flags |= 1u << s;
        tri.edge[s] = static_cast<std::int16_t>(mesh.links.size() - 1);
        ++added;
        break;
      }
    }
  }
  return added;
}

void sink(Mesh& mesh) {
  if (!mesh.triangles.empty() &&
      std::all_of(mesh.triangles.begin(), mesh.triangles.end(), [](const Triangle& t) { return (t.flags & k_flag_deleted) != 0; })) {
    return;
  }
  for (auto& v : mesh.vertices) v[2] -= k_sink_depth;
  for (auto& t : mesh.triangles) t.flags |= k_flag_deleted;
}

const char* issue_code(IssueKind kind) {
  switch (kind) {
    case IssueKind::degenerate: return "NavmeshDegenerate";
    case IssueKind::inverted: return "NavmeshInverted";
    case IssueKind::bad_index: return "NavmeshBadIndex";
    case IssueKind::stale_edge: return "NavmeshStaleEdge";
    case IssueKind::unlinked_edge: return "NavmeshUnlinkedEdge";
    case IssueKind::overlap: return "NavmeshOverlap";
    case IssueKind::island: return "NavmeshIsland";
  }
  return "Navmesh";
}

namespace {

bool has_back_link(const Mesh& mesh, std::size_t t, std::size_t s) {
  const auto& tri = mesh.triangles[t];
  const auto e = tri.edge[s];
  if (e < 0 || static_cast<std::size_t>(e) >= mesh.triangles.size()) return false;
  const auto& other = mesh.triangles[static_cast<std::size_t>(e)];
  for (std::size_t o = 0; o < 3; ++o) {
    if (!is_extra(other, o) && other.edge[o] == static_cast<std::int16_t>(t) && other.v[o] == tri.v[(s + 1) % 3] &&
        other.v[(o + 1) % 3] == tri.v[s]) {
      return true;
    }
  }
  return false;
}

void check_triangles(const Mesh& mesh, std::vector<Issue>& issues, std::vector<bool>& usable) {
  const auto count = mesh.triangles.size();
  for (std::size_t t = 0; t < count; ++t) {
    const auto& tri = mesh.triangles[t];
    if (!in_range(mesh, tri)) {
      issues.push_back({IssueKind::bad_index, static_cast<std::int32_t>(t), -1, 1});
      continue;
    }
    usable[t] = true;
    const float z = cross_z(mesh.vertices[tri.v[0]], mesh.vertices[tri.v[1]], mesh.vertices[tri.v[2]]);
    if (std::fabs(z) < 1e-3f) {
      issues.push_back({IssueKind::degenerate, static_cast<std::int32_t>(t), -1, 1});
    } else if (z < 0.0f) {
      issues.push_back({IssueKind::inverted, static_cast<std::int32_t>(t), -1, 1});
    }
    for (std::size_t s = 0; s < 3; ++s) {
      const auto e = tri.edge[s];
      if (is_extra(tri, s)) {
        if (e < 0 || static_cast<std::size_t>(e) >= mesh.links.size()) {
          issues.push_back({IssueKind::bad_index, static_cast<std::int32_t>(t), static_cast<std::int32_t>(s), 1});
        }
        continue;
      }
      if (e != -1 && !has_back_link(mesh, t, s)) {
        issues.push_back({IssueKind::stale_edge, static_cast<std::int32_t>(t), static_cast<std::int32_t>(s), 1});
      }
    }
  }
  for (const auto& d : mesh.doors) {
    if (d.triangle < 0 || static_cast<std::size_t>(d.triangle) >= count) {
      issues.push_back({IssueKind::bad_index, d.triangle, -1, 1});
    }
  }
}

void check_unlinked_edges(const Mesh& mesh, const std::vector<bool>& usable, std::vector<Issue>& issues) {
  const auto count = mesh.triangles.size();
  std::unordered_map<std::uint64_t, std::vector<std::pair<std::size_t, std::size_t>>> starts;
  for (std::size_t t = 0; t < count; ++t) {
    if (!usable[t]) continue;
    const auto& tri = mesh.triangles[t];
    for (std::size_t s = 0; s < 3; ++s) {
      if (tri.edge[s] == -1 && !is_extra(tri, s)) starts[xy_key(mesh.vertices[tri.v[s]])].push_back({t, s});
    }
  }
  for (std::size_t t = 0; t < count; ++t) {
    if (!usable[t]) continue;
    const auto& tri = mesh.triangles[t];
    for (std::size_t s = 0; s < 3; ++s) {
      if (tri.edge[s] != -1 || is_extra(tri, s)) continue;
      const auto found = starts.find(xy_key(mesh.vertices[tri.v[(s + 1) % 3]]));
      if (found == starts.end()) continue;
      for (const auto& [ot, os] : found->second) {
        const auto& other = mesh.triangles[ot];
        if (ot != t && xy_key(mesh.vertices[other.v[(os + 1) % 3]]) == xy_key(mesh.vertices[tri.v[s]]) &&
            std::fabs(mesh.vertices[other.v[os]][2] - mesh.vertices[tri.v[(s + 1) % 3]][2]) < k_overlap_z) {
          issues.push_back({IssueKind::unlinked_edge, static_cast<std::int32_t>(t), static_cast<std::int32_t>(s), 1});
          break;
        }
      }
    }
  }
}

void check_overlaps(const Mesh& mesh, const std::vector<bool>& usable, std::vector<Issue>& issues) {
  const auto count = mesh.triangles.size();
  std::vector<std::size_t> order;
  std::vector<float> min_x(count), max_x(count);
  for (std::size_t t = 0; t < count; ++t) {
    if (!usable[t]) continue;
    const auto& tri = mesh.triangles[t];
    min_x[t] = std::min({mesh.vertices[tri.v[0]][0], mesh.vertices[tri.v[1]][0], mesh.vertices[tri.v[2]][0]});
    max_x[t] = std::max({mesh.vertices[tri.v[0]][0], mesh.vertices[tri.v[1]][0], mesh.vertices[tri.v[2]][0]});
    order.push_back(t);
  }
  std::sort(order.begin(), order.end(), [&](std::size_t a, std::size_t b) { return min_x[a] < min_x[b]; });
  const auto points = [&](std::size_t t) {
    const auto& tri = mesh.triangles[t];
    return std::array<Vertex, 3>{mesh.vertices[tri.v[0]], mesh.vertices[tri.v[1]], mesh.vertices[tri.v[2]]};
  };
  std::size_t overlaps = 0;
  for (std::size_t i = 0; i < order.size() && overlaps < k_max_overlap_issues; ++i) {
    const auto a = order[i];
    const auto pa = points(a);
    for (std::size_t j = i + 1; j < order.size() && min_x[order[j]] < max_x[a] && overlaps < k_max_overlap_issues; ++j) {
      const auto b = order[j];
      const auto pb = points(b);
      if (separated(pa, pb)) continue;
      const auto ca = centroid(pa), cb = centroid(pb);
      bool ok_b = false, ok_a = false;
      const float zb = plane_z(pb, ca[0], ca[1], ok_b);
      const float za = plane_z(pa, cb[0], cb[1], ok_a);
      if ((ok_b && std::fabs(ca[2] - zb) <= k_overlap_z) || (ok_a && std::fabs(cb[2] - za) <= k_overlap_z)) {
        ++overlaps;
        issues.push_back({IssueKind::overlap, static_cast<std::int32_t>(std::min(a, b)), -1, static_cast<std::uint32_t>(std::max(a, b))});
      }
    }
  }
}

void check_islands(const Mesh& mesh, std::vector<Issue>& issues) {
  const auto count = mesh.triangles.size();
  std::vector<std::size_t> parent(count);
  std::iota(parent.begin(), parent.end(), 0);
  const auto find = [&](std::size_t x) {
    while (parent[x] != x) {
      parent[x] = parent[parent[x]];
      x = parent[x];
    }
    return x;
  };
  for (std::size_t t = 0; t < count; ++t) {
    const auto& tri = mesh.triangles[t];
    for (std::size_t s = 0; s < 3; ++s) {
      const auto e = tri.edge[s];
      if (!is_extra(tri, s) && e >= 0 && static_cast<std::size_t>(e) < count) parent[find(t)] = find(static_cast<std::size_t>(e));
    }
  }
  std::unordered_map<std::size_t, std::size_t> size;
  std::unordered_map<std::size_t, bool> external;
  std::unordered_map<std::size_t, std::size_t> first;
  for (std::size_t t = 0; t < count; ++t) {
    const auto root = find(t);
    ++size[root];
    first.emplace(root, t);
    const auto& tri = mesh.triangles[t];
    if ((tri.flags & (k_flag_extra_edge_mask | k_flag_door)) != 0) external[root] = true;
  }
  std::size_t main_root = 0, main_size = 0;
  for (const auto& [root, n] : size) {
    if (n > main_size || (n == main_size && root < main_root)) std::tie(main_root, main_size) = std::pair{root, n};
  }
  for (const auto& [root, n] : size) {
    if (root == main_root || external[root]) continue;
    issues.push_back({IssueKind::island, static_cast<std::int32_t>(first[root]), -1, static_cast<std::uint32_t>(n)});
  }
}

}  // namespace

std::vector<Issue> check(const Mesh& mesh) {
  std::vector<Issue> issues;
  std::vector<bool> usable(mesh.triangles.size(), false);
  check_triangles(mesh, issues, usable);
  check_unlinked_edges(mesh, usable, issues);
  check_overlaps(mesh, usable, issues);
  check_islands(mesh, issues);
  std::sort(issues.begin(), issues.end(), [](const Issue& a, const Issue& b) {
    return std::tie(a.kind, a.triangle, a.edge) < std::tie(b.kind, b.triangle, b.edge);
  });
  return issues;
}

}  // namespace fo4::navmesh
