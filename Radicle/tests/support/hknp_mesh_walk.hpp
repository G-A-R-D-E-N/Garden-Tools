#pragma once

#include "fo4/nif/havok/hknp_decode.hpp"
#include "fo4/nif/havok/hknp_packfile.hpp"

#include <algorithm>
#include <string>
#include <sstream>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <limits>
#include <utility>
#include <vector>

namespace hknp_mesh_walk {

struct Triangle {
  std::vector<fo4::nif::HknpVec3> corners;
  std::uint32_t material{0};
};

struct Walk {
  std::vector<std::size_t> leaves;
  bool in_range{true};
};

inline std::uint32_t u32_at(const fo4::nif::HknpPackObject& object, std::size_t offset) {
  std::uint32_t value = 0;
  for (std::size_t i = 0; i < 4; ++i) {
    value |= static_cast<std::uint32_t>(std::to_integer<std::uint8_t>(object.bytes.at(offset + i))) << (8 * i);
  }
  return value;
}

inline std::uint32_t local_target(const fo4::nif::HknpPackObject& object, std::size_t source) {
  for (const auto& fixup : object.local) {
    if (fixup.source == source) return fixup.target;
  }
  return 0xFFFFFFFFU;
}

inline Walk mesh_tree_leaves(const fo4::nif::HknpPackObject& data, std::uint32_t at, std::size_t nodes) {
  Walk walk;
  std::vector<std::size_t> pending{0};
  while (!pending.empty()) {
    const std::size_t index = pending.back();
    pending.pop_back();
    if (index >= nodes) {
      walk.in_range = false;
      continue;
    }
    const auto link = std::to_integer<std::uint8_t>(data.bytes.at(at + 4 * index + 3));
    if ((link & 1U) == 0) {
      walk.leaves.push_back(link / 2U);
      continue;
    }
    const std::size_t left = link / 2U;
    pending.push_back(index + 1);
    pending.push_back(index + 2 * left);
  }
  return walk;
}

inline Walk section_tree_leaves(const fo4::nif::HknpPackObject& data, std::uint32_t at, std::size_t nodes) {
  Walk walk;
  std::vector<std::size_t> pending{0};
  while (!pending.empty()) {
    const std::size_t index = pending.back();
    pending.pop_back();
    if (index >= nodes) {
      walk.in_range = false;
      continue;
    }
    const std::size_t node = at + 5 * index;
    const auto hi = std::to_integer<std::uint8_t>(data.bytes.at(node + 3));
    const auto lo = std::to_integer<std::uint8_t>(data.bytes.at(node + 4));
    const std::size_t value = (static_cast<std::size_t>(hi & 0x7FU) << 8) | lo;
    if ((hi & 0x80U) == 0) {
      walk.leaves.push_back(value);
      continue;
    }
    pending.push_back(index + 1);
    pending.push_back(index + 2 * value);
  }
  return walk;
}

inline float f32_at(const fo4::nif::HknpPackObject& object, std::size_t offset) {
  const std::uint32_t bits = u32_at(object, offset);
  float value = 0.0f;
  std::memcpy(&value, &bits, sizeof(value));
  return value;
}

inline std::uint8_t u8_at(const fo4::nif::HknpPackObject& object, std::size_t offset) {
  return std::to_integer<std::uint8_t>(object.bytes.at(offset));
}

struct BvhQueryResult {
  std::size_t visited_sections{0};
  std::size_t visited_prims{0};
  bool shared_vertices_split_valid{true};
  bool bounds_contain_prims{true};
  bool all_vertices_packed{true};
};

inline BvhQueryResult query_compressed_mesh_bvh(const fo4::nif::HknpPackObject& data,
                                                const fo4::nif::HknpVec3& query_min,
                                                const fo4::nif::HknpVec3& query_max) {
  BvhQueryResult out;
  struct Box {
    fo4::nif::HknpVec3 lo;
    fo4::nif::HknpVec3 hi;
  };
  const auto overlaps = [](const Box& a, const Box& b) {
    for (std::size_t k = 0; k < 3; ++k) {
      if (a.hi[k] < b.lo[k] || b.hi[k] < a.lo[k]) return false;
    }
    return true;
  };
  const auto child_box = [&data](const Box& parent, std::size_t node_offset) {
    Box child = parent;
    for (std::size_t a = 0; a < 3; ++a) {
      const auto byte = u8_at(data, node_offset + a);
      const float span = parent.hi[a] - parent.lo[a];
      const auto lo = static_cast<float>((byte >> 4) * (byte >> 4)) / 226.0f;
      const auto hi = static_cast<float>((byte & 0x0FU) * (byte & 0x0FU)) / 226.0f;
      child.lo[a] = parent.lo[a] + lo * span;
      child.hi[a] = parent.hi[a] - hi * span;
    }
    return child;
  };

  const Box query{query_min, query_max};
  const Box domain{{f32_at(data, 0x20), f32_at(data, 0x24), f32_at(data, 0x28)},
                   {f32_at(data, 0x30), f32_at(data, 0x34), f32_at(data, 0x38)}};
  const std::uint32_t st_at = local_target(data, 0x10);
  const std::size_t st_nodes = u32_at(data, 0x18);
  const std::uint32_t sec_base = local_target(data, 0x50);
  const std::uint32_t prim_base = local_target(data, 0x60);
  const std::uint32_t packed_base = local_target(data, 0x80);
  const std::size_t packed_total = u32_at(data, 0x88);

  std::vector<std::pair<std::size_t, Box>> sec_stack{{0, domain}};
  while (!sec_stack.empty()) {
    const auto [idx, parent_box] = sec_stack.back();
    sec_stack.pop_back();
    if (idx >= st_nodes) {
      out.bounds_contain_prims = false;
      continue;
    }
    const std::size_t node = st_at + 5 * idx;
    const Box own = child_box(parent_box, node);
    if (!overlaps(own, query)) continue;
    const auto hi = u8_at(data, node + 3);
    const auto lo = u8_at(data, node + 4);
    const std::size_t value = (static_cast<std::size_t>(hi & 0x7FU) << 8) | lo;
    if ((hi & 0x80U) != 0) {
      sec_stack.push_back({idx + 1, own});
      sec_stack.push_back({idx + 2 * value, own});
      continue;
    }

    ++out.visited_sections;
    const std::size_t rec = sec_base + 0x60 * value;
    const std::uint32_t mt_at = local_target(data, rec);
    const std::size_t mt_nodes = u32_at(data, rec + 0x08);
    const Box sec_box{{f32_at(data, rec + 0x10), f32_at(data, rec + 0x14), f32_at(data, rec + 0x18)},
                      {f32_at(data, rec + 0x20), f32_at(data, rec + 0x24), f32_at(data, rec + 0x28)}};
    const fo4::nif::HknpVec3 cmin{f32_at(data, rec + 0x30), f32_at(data, rec + 0x34), f32_at(data, rec + 0x38)};
    const fo4::nif::HknpVec3 step{f32_at(data, rec + 0x3c), f32_at(data, rec + 0x40), f32_at(data, rec + 0x44)};
    const std::uint32_t first_packed = u32_at(data, rec + 0x48);
    const std::uint32_t shared_word = u32_at(data, rec + 0x4c);
    const std::uint32_t packed_limit = shared_word & 0xFFU;
    const std::uint32_t num_packed = u8_at(data, rec + 0x58);
    const std::uint32_t first_prim = u32_at(data, rec + 0x50) >> 8;
    if (packed_limit != num_packed) out.shared_vertices_split_valid = false;

    std::vector<std::pair<std::size_t, Box>> prim_stack{{0, sec_box}};
    while (!prim_stack.empty()) {
      const auto [pidx, pparent] = prim_stack.back();
      prim_stack.pop_back();
      if (pidx >= mt_nodes) {
        out.bounds_contain_prims = false;
        continue;
      }
      const std::size_t pnode = mt_at + 4 * pidx;
      const Box pown = child_box(pparent, pnode);
      if (!overlaps(pown, query)) continue;
      const auto link = u8_at(data, pnode + 3);
      if ((link & 1U) != 0) {
        prim_stack.push_back({pidx + 1, pown});
        prim_stack.push_back({pidx + (link & ~1U), pown});
        continue;
      }
      ++out.visited_prims;
      const std::size_t prim = first_prim + (link >> 1);
      const std::size_t pat = prim_base + 4 * prim;
      for (std::size_t corner = 0; corner < 4; ++corner) {
        const std::uint32_t local_v = u8_at(data, pat + corner);
        if (local_v >= packed_limit || first_packed + local_v >= packed_total) {
          out.all_vertices_packed = false;
          continue;
        }
        const std::uint32_t word = u32_at(data, packed_base + 4 * (first_packed + local_v));
        const fo4::nif::HknpVec3 pos{
            cmin[0] + static_cast<float>(word & 0x7FFU) * step[0],
            cmin[1] + static_cast<float>((word >> 11) & 0x7FFU) * step[1],
            cmin[2] + static_cast<float>((word >> 22) & 0x3FFU) * step[2],
        };
        for (std::size_t a = 0; a < 3; ++a) {
          const float eps = std::max(1.0e-4f, std::fabs(sec_box.hi[a] - sec_box.lo[a]) * 1.0e-4f);
          if (pos[a] < pown.lo[a] - eps || pos[a] > pown.hi[a] + eps) out.bounds_contain_prims = false;
        }
      }
    }
  }
  return out;
}

inline std::vector<Triangle> triangles_of(const fo4::nif::HknpShape& shape) {
  std::vector<Triangle> out;
  out.reserve(shape.mesh_triangles.size());
  for (const auto& tri : shape.mesh_triangles) {
    Triangle t;
    const std::size_t used = tri.quad ? 4 : 3;
    for (std::size_t k = 0; k < used; ++k) t.corners.push_back(shape.mesh_vertices.at(tri.indices[k]));
    t.material = tri.material_crc;
    out.push_back(std::move(t));
  }
  return out;
}

inline float distance(const fo4::nif::HknpVec3& a, const fo4::nif::HknpVec3& b) {
  return std::sqrt((a[0] - b[0]) * (a[0] - b[0]) + (a[1] - b[1]) * (a[1] - b[1]) + (a[2] - b[2]) * (a[2] - b[2]));
}

struct MatchResult {
  std::size_t matched{0};
  std::size_t unmatched{0};
  float worst{0.0f};
  std::string first_unmatched;
};

inline std::string describe_triangle(const Triangle& triangle) {
  std::ostringstream out;
  for (const auto& corner : triangle.corners) out << " (" << corner[0] << ' ' << corner[1] << ' ' << corner[2] << ')';
  out << " material " << triangle.material;
  return out.str();
}

inline std::string describe_unmatched(const Triangle& in, const std::vector<Triangle>& output, float tol) {
  float best = std::numeric_limits<float>::max();
  const Triangle* nearest = nullptr;
  for (const auto& candidate : output) {
    float worst_corner = 0.0f;
    for (const auto& corner : in.corners) {
      float closest = std::numeric_limits<float>::max();
      for (const auto& other : candidate.corners) closest = std::min(closest, distance(corner, other));
      worst_corner = std::max(worst_corner, closest);
    }
    if (worst_corner < best) {
      best = worst_corner;
      nearest = &candidate;
    }
  }
  std::ostringstream out;
  out << "tolerance " << tol << ", input" << describe_triangle(in);
  if (nearest != nullptr) out << ", nearest output off by " << best << ":" << describe_triangle(*nearest);
  return out.str();
}

inline float min_x(const Triangle& triangle) {
  float lowest = std::numeric_limits<float>::max();
  for (const auto& corner : triangle.corners) lowest = std::min(lowest, corner[0]);
  return lowest;
}

inline MatchResult match_triangles(const std::vector<Triangle>& input, std::vector<Triangle> output, float tol) {
  std::sort(output.begin(), output.end(), [](const Triangle& a, const Triangle& b) {
    return min_x(a) < min_x(b);
  });
  std::vector<bool> used(output.size(), false);
  MatchResult result;
  for (const auto& in : input) {
    const float lo = min_x(in) - tol;
    const auto first = std::lower_bound(output.begin(), output.end(), lo, [](const Triangle& t, float value) {
      return min_x(t) < value;
    });
    bool found = false;
    float best = std::numeric_limits<float>::max();
    std::size_t best_index = 0;
    for (auto it = first; it != output.end() && min_x(*it) <= min_x(in) + tol; ++it) {
      const std::size_t index = static_cast<std::size_t>(it - output.begin());
      if (used[index] || it->material != in.material || it->corners.size() != in.corners.size()) continue;
      float worst_corner = 0.0f;
      bool all = true;
      for (const auto& corner : in.corners) {
        float nearest = std::numeric_limits<float>::max();
        for (const auto& other : it->corners) nearest = std::min(nearest, distance(corner, other));
        if (nearest > tol) {
          all = false;
          break;
        }
        worst_corner = std::max(worst_corner, nearest);
      }
      if (all && worst_corner < best) {
        best = worst_corner;
        best_index = index;
        found = true;
      }
    }
    if (found) {
      used[best_index] = true;
      ++result.matched;
      result.worst = std::max(result.worst, best);
    } else {
      ++result.unmatched;
      if (result.first_unmatched.empty()) result.first_unmatched = describe_unmatched(in, output, tol);
    }
  }
  return result;
}

}
