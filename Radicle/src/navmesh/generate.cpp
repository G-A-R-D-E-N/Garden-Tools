#include "fo4/navmesh/generate.hpp"

#include <algorithm>
#include <cmath>
#include <limits>

namespace fo4::navmesh {
namespace {

constexpr float k_far = 1.0e30f;
constexpr std::size_t k_max_columns = 4000000;

struct Span {
  float zmin{0};
  float zmax{0};
  float zv{0};
  float wmin{k_far};
  float wmax{-k_far};
  bool walk{false};
};

struct Node {
  std::size_t column{0};
  float h{0};
  float thick{0};
  float zmax{0};
  float ceiling{k_far};
};

void clip(std::vector<Vertex>& poly, int axis, float value, bool greater) {
  std::vector<Vertex> out;
  const auto inside = [&](const Vertex& p) { return greater ? p[axis] >= value : p[axis] <= value; };
  for (std::size_t i = 0; i < poly.size(); ++i) {
    const auto& cur = poly[i];
    const auto& prev = poly[(i + poly.size() - 1) % poly.size()];
    const bool cur_in = inside(cur);
    if (cur_in != inside(prev)) {
      const float t = (value - prev[axis]) / (cur[axis] - prev[axis]);
      Vertex x{prev[0] + (cur[0] - prev[0]) * t, prev[1] + (cur[1] - prev[1]) * t, prev[2] + (cur[2] - prev[2]) * t};
      x[axis] = value;
      out.push_back(x);
    }
    if (cur_in) out.push_back(cur);
  }
  poly.swap(out);
}

std::vector<Span> merge(std::vector<Span> spans, float climb) {
  std::sort(spans.begin(), spans.end(), [](const Span& a, const Span& b) { return a.zmin < b.zmin; });
  std::vector<Span> out;
  for (const auto& next : spans) {
    if (out.empty() || next.zmin > out.back().zmax) {
      out.push_back(next);
      continue;
    }
    auto& cur = out.back();
    const bool both = cur.wmax >= cur.wmin && next.wmax >= next.wmin;
    const bool apart = both && std::max(cur.wmin, next.wmin) - std::min(cur.wmax, next.wmax) > climb;
    const bool joined = std::fabs(next.zmax - cur.zmax) <= climb && !apart;
    const Span& pick = joined ? (cur.walk != next.walk ? (cur.walk ? cur : next) : (next.zmax > cur.zmax ? next : cur))
                              : ((both ? next.wmax > cur.wmax : next.zmax > cur.zmax) ? next : cur);
    Span merged = pick;
    merged.zmin = std::min(cur.zmin, next.zmin);
    merged.zmax = std::max(cur.zmax, next.zmax);
    if (joined) {
      merged.walk = cur.walk || next.walk;
      merged.wmin = std::min(cur.wmin, next.wmin);
      merged.wmax = std::max(cur.wmax, next.wmax);
    }
    cur = merged;
  }
  return out;
}

Generated run(std::span<const SoupTriangle> soup, const Bounds& bounds, const GenerateSettings& s, float cell_size) {
  Generated result;
  result.cell_size = cell_size;
  const float extent_x = bounds.max[0] - bounds.min[0];
  const float extent_y = bounds.max[1] - bounds.min[1];
  if (!(extent_x > 0.0f) || !(extent_y > 0.0f)) return result;
  const int nx = std::max(1, static_cast<int>(std::ceil(extent_x / cell_size)));
  const int ny = std::max(1, static_cast<int>(std::ceil(extent_y / cell_size)));
  const std::size_t width = static_cast<std::size_t>(nx) + 1;
  const std::size_t columns = width * (static_cast<std::size_t>(ny) + 1);
  if (columns > k_max_columns) return result;
  const float step_x = extent_x / static_cast<float>(nx);
  const float step_y = extent_y / static_cast<float>(ny);
  const float min_normal_z = std::cos(s.max_slope_degrees * 3.14159265358979f / 180.0f);

  std::vector<std::vector<Span>> grid(columns);
  for (const auto& tri : soup) {
    const auto& a = tri.p[0];
    const auto& b = tri.p[1];
    const auto& c = tri.p[2];
    const float ux = b[0] - a[0], uy = b[1] - a[1], uz = b[2] - a[2];
    const float vx = c[0] - a[0], vy = c[1] - a[1], vz = c[2] - a[2];
    const float nxv = uy * vz - uz * vy, nyv = uz * vx - ux * vz, nzv = ux * vy - uy * vx;
    const float length = std::sqrt(nxv * nxv + nyv * nyv + nzv * nzv);
    if (!(length > 1e-9f)) continue;
    const bool walk = nzv / length >= min_normal_z;
    const float lo_x = std::min({a[0], b[0], c[0]}), hi_x = std::max({a[0], b[0], c[0]});
    const float lo_y = std::min({a[1], b[1], c[1]}), hi_y = std::max({a[1], b[1], c[1]});
    const int i0 = std::clamp(static_cast<int>(std::floor((lo_x - bounds.min[0]) / step_x + 0.5f)), 0, nx);
    const int i1 = std::clamp(static_cast<int>(std::floor((hi_x - bounds.min[0]) / step_x + 0.5f)), 0, nx);
    const int j0 = std::clamp(static_cast<int>(std::floor((lo_y - bounds.min[1]) / step_y + 0.5f)), 0, ny);
    const int j1 = std::clamp(static_cast<int>(std::floor((hi_y - bounds.min[1]) / step_y + 0.5f)), 0, ny);
    if (hi_x < bounds.min[0] - step_x || lo_x > bounds.max[0] + step_x || hi_y < bounds.min[1] - step_y ||
        lo_y > bounds.max[1] + step_y) {
      continue;
    }
    for (int j = j0; j <= j1; ++j) {
      for (int i = i0; i <= i1; ++i) {
        const float cx = bounds.min[0] + static_cast<float>(i) * step_x;
        const float cy = bounds.min[1] + static_cast<float>(j) * step_y;
        std::vector<Vertex> poly{a, b, c};
        clip(poly, 0, cx - step_x * 0.5f, true);
        clip(poly, 0, cx + step_x * 0.5f, false);
        clip(poly, 1, cy - step_y * 0.5f, true);
        clip(poly, 1, cy + step_y * 0.5f, false);
        if (poly.empty()) continue;
        Span span;
        span.zmin = span.zmax = poly.front()[2];
        float sum = 0.0f;
        for (const auto& p : poly) {
          span.zmin = std::min(span.zmin, p[2]);
          span.zmax = std::max(span.zmax, p[2]);
          sum += p[2];
        }
        span.zv = sum / static_cast<float>(poly.size());
        span.walk = walk;
        if (walk) {
          span.wmin = span.zmin;
          span.wmax = span.zmax;
        }
        grid[static_cast<std::size_t>(j) * width + static_cast<std::size_t>(i)].push_back(span);
      }
    }
  }

  std::vector<std::size_t> first(columns + 1, 0);
  std::vector<Node> nodes;
  for (std::size_t col = 0; col < columns; ++col) {
    auto spans = merge(std::move(grid[col]), s.max_climb);
    for (std::size_t k = 1; k < spans.size(); ++k) {
      if (!spans[k].walk && spans[k - 1].walk && spans[k].zmax - spans[k - 1].zmax <= s.max_climb) {
        spans[k].walk = true;
        spans[k].wmin = spans[k].zmin;
        spans[k].wmax = spans[k].zmax;
      }
    }
    first[col] = nodes.size();
    for (std::size_t k = 0; k < spans.size(); ++k) {
      if (!spans[k].walk) continue;
      const float ceiling = k + 1 < spans.size() ? spans[k + 1].zmin : k_far;
      const float top = spans[k].wmax >= spans[k].wmin ? spans[k].wmax : spans[k].zmax;
      const float bottom = spans[k].wmax >= spans[k].wmin ? spans[k].wmin : spans[k].zmin;
      if (ceiling - top < s.agent_height) continue;
      nodes.push_back({col, spans[k].zv, top - bottom, top, ceiling});
    }
  }
  first[columns] = nodes.size();

  const auto connected = [&](const Node& a, const Node& b) {
    return std::fabs(a.h - b.h) <= s.max_climb + 0.5f * (a.thick + b.thick) &&
           std::min(a.ceiling, b.ceiling) - std::max(a.zmax, b.zmax) >= s.agent_height;
  };
  const auto neighbours = [&](std::size_t node, int dx, int dy, std::vector<std::size_t>& out) {
    out.clear();
    const int i = static_cast<int>(nodes[node].column % width) + dx;
    const int j = static_cast<int>(nodes[node].column / width) + dy;
    if (i < 0 || i > nx || j < 0 || j > ny) return false;
    const auto col = static_cast<std::size_t>(j) * width + static_cast<std::size_t>(i);
    for (std::size_t k = first[col]; k < first[col + 1]; ++k) {
      if (connected(nodes[node], nodes[k])) out.push_back(k);
    }
    return true;
  };

  std::vector<bool> alive(nodes.size(), true);
  const int radius_i = static_cast<int>(std::ceil(s.agent_radius / std::min(step_x, step_y)));
  std::vector<std::size_t> found;
  std::vector<std::size_t> boundary;
  static constexpr int dirs[4][2] = {{1, 0}, {-1, 0}, {0, 1}, {0, -1}};
  for (std::size_t n = 0; n < nodes.size(); ++n) {
    for (const auto& d : dirs) {
      if (neighbours(n, d[0], d[1], found) && found.empty()) {
        boundary.push_back(n);
        break;
      }
    }
  }
  for (const auto n : boundary) {
    const int bi = static_cast<int>(nodes[n].column % width);
    const int bj = static_cast<int>(nodes[n].column / width);
    for (int dj = -radius_i; dj <= radius_i; ++dj) {
      for (int di = -radius_i; di <= radius_i; ++di) {
        const int i = bi + di, j = bj + dj;
        if (i < 0 || i > nx || j < 0 || j > ny) continue;
        if (std::hypot(static_cast<float>(di) * step_x, static_cast<float>(dj) * step_y) >= s.agent_radius) continue;
        const auto col = static_cast<std::size_t>(j) * width + static_cast<std::size_t>(i);
        for (std::size_t k = first[col]; k < first[col + 1]; ++k) {
          if (std::fabs(nodes[k].h - nodes[n].h) <= s.max_climb + step_x) alive[k] = false;
        }
      }
    }
  }

  constexpr std::size_t none = static_cast<std::size_t>(-1);
  std::vector<std::size_t> east(nodes.size(), none), north(nodes.size(), none), west(nodes.size(), none),
      south(nodes.size(), none);
  const auto best = [&](std::size_t n, const std::vector<std::size_t>& taken, std::vector<std::size_t>& list) {
    std::size_t pick = none;
    for (const auto k : list) {
      if (!alive[k] || taken[k] != none) continue;
      if (pick == none || std::fabs(nodes[k].h - nodes[n].h) < std::fabs(nodes[pick].h - nodes[n].h)) pick = k;
    }
    return pick;
  };
  for (std::size_t n = 0; n < nodes.size(); ++n) {
    if (!alive[n]) continue;
    if (neighbours(n, 1, 0, found)) {
      const auto k = best(n, west, found);
      if (k != none) east[n] = k, west[k] = n;
    }
    if (neighbours(n, 0, 1, found)) {
      const auto k = best(n, south, found);
      if (k != none) north[n] = k, south[k] = n;
    }
  }

  std::vector<std::int32_t> vertex_of(nodes.size(), -1);
  const auto vertex = [&](std::size_t n) {
    if (vertex_of[n] < 0) {
      vertex_of[n] = static_cast<std::int32_t>(result.vertices.size());
      result.vertices.push_back({bounds.min[0] + static_cast<float>(nodes[n].column % width) * step_x,
                                 bounds.min[1] + static_cast<float>(nodes[n].column / width) * step_y, nodes[n].h});
    }
    return static_cast<std::uint16_t>(vertex_of[n]);
  };
  const auto emit = [&](std::size_t a, std::size_t b, std::size_t c) {
    Triangle t;
    t.v = {vertex(a), vertex(b), vertex(c)};
    result.triangles.push_back(t);
  };
  for (std::size_t a = 0; a < nodes.size(); ++a) {
    if (!alive[a]) continue;
    const auto b = east[a], c = north[a];
    const auto d = b != none ? north[b] : none;
    const auto d2 = c != none ? east[c] : none;
    if (b != none && c != none && d != none && d == d2) {
      emit(a, b, d);
      emit(a, d, c);
    } else if (b != none && c != none) {
      emit(a, b, c);
    } else if (b != none && d != none) {
      emit(a, b, d);
    } else if (c != none && d2 != none) {
      emit(a, d2, c);
    }
  }
  for (std::size_t b = 0; b < nodes.size(); ++b) {
    if (!alive[b] || west[b] != none || north[b] == none) continue;
    const auto d = north[b];
    const auto c = west[d];
    if (c != none && south[c] == none) emit(b, d, c);
  }
  return result;
}

}  // namespace

std::optional<std::string> check_settings(const GenerateSettings& s) {
  if (!(s.cell_size >= 8.0f) || !(s.cell_size <= 512.0f)) return "cell size must be between 8 and 512";
  if (!(s.agent_height > 0.0f) || !(s.agent_height <= 1024.0f)) return "agent height must be between 1 and 1024";
  if (!(s.agent_radius >= 0.0f) || !(s.agent_radius <= 512.0f)) return "agent radius must be between 0 and 512";
  if (!(s.max_climb >= 0.0f) || !(s.max_climb <= 512.0f)) return "max climb must be between 0 and 512";
  if (!(s.max_slope_degrees > 0.0f) || !(s.max_slope_degrees < 90.0f)) return "max slope must be between 0 and 90 degrees";
  return std::nullopt;
}

Bounds bounds_of(std::span<const SoupTriangle> soup) {
  Bounds b;
  if (soup.empty()) return b;
  b.min = b.max = soup.front().p[0];
  for (const auto& tri : soup) {
    for (const auto& p : tri.p) {
      for (std::size_t a = 0; a < 3; ++a) {
        b.min[a] = std::min(b.min[a], p[a]);
        b.max[a] = std::max(b.max[a], p[a]);
      }
    }
  }
  return b;
}

Generated generate(std::span<const SoupTriangle> soup, const Bounds& bounds, const GenerateSettings& settings) {
  float size = settings.cell_size;
  Generated result;
  for (int attempt = 0; attempt < 16; ++attempt) {
    result = run(soup, bounds, settings, size);
    if (result.triangles.size() <= k_max_triangles && result.vertices.size() <= k_max_vertices) return result;
    size *= 1.25f;
  }
  return Generated{};
}

}  // namespace fo4::navmesh
