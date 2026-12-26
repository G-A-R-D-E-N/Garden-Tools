#include "fo4/previs/uvd.hpp"
#include "uvd_tile_internal.hpp"
#include <algorithm>
#include <string>
#include <utility>
#include "fo4/previs/csg.hpp"
#include <cmath>
#include <compare>
#include <map>
#include <stdexcept>
#include <vector>

namespace fo4::previs {

using namespace detail;

std::uint64_t uvd_node_region_bytes(std::uint64_t n) {
  return align16(align4((n + 3) / 4) + align4(2 * (n / 256)) + n / 16 - n / 256);
}

std::uint64_t uvd_leaf_map_bytes(std::uint64_t node_count, std::uint64_t map_width) {
  return ((node_count + 1) / 2 * map_width + 7) / 8;
}

std::uint64_t uvd_slot_path_bytes(std::uint64_t slots, std::uint64_t path_bits) { return (slots * path_bits + 7) / 8; }

std::uint64_t uvd_run_list_bytes(std::uint64_t count, std::uint64_t bits) { return (count * bits + 7) / 8; }

namespace {

class Reader {
public:
  Reader(std::span<const std::byte> bytes, std::uint64_t base, std::uint64_t limit, std::string label)
      : bytes_(bytes), base_(base), limit_(limit), label_(std::move(label)) {}

  std::uint64_t pos{0};

  const std::string& label() const { return label_; }
  void set_limit(std::uint64_t limit) { limit_ = limit; }

  std::uint32_t u32(std::uint64_t o) const {
    need(o, 4);
    return rd32(bytes_, base_ + o);
  }
  std::uint32_t u16(std::uint64_t o) const {
    need(o, 2);
    return rd16(bytes_, base_ + o);
  }
  float f32(std::uint64_t o) const {
    need(o, 4);
    return rdf(bytes_, base_ + o);
  }

  // Constraint: a region starts exactly where the previous one ended, an absent region has offset 0, and every byte between a payload and its 16-byte boundary is zero.
  UvdBytes take(const std::string& name, std::uint64_t off, std::int64_t len, bool whole = false) {
    if (len == 0) {
      if (off != 0) {
        fail(label_ + name + ": offset " + hex(off) + " for an empty region");
      }
      return {};
    }
    if (len < 0) {
      fail(label_ + name + ": ends before it starts");
    }
    if (off != pos) {
      fail(label_ + name + ": at " + hex(off) + ", expected " + hex(pos));
    }
    const std::uint64_t length = static_cast<std::uint64_t>(len);
    const std::uint64_t end = align16(off + length);
    if (base_ + end > limit_) {
      fail(label_ + name + ": " + hex(end) + " runs past the end");
    }
    if (!whole) {
      for (std::uint64_t p = base_ + off + length; p < base_ + end; ++p) {
        if (bytes_[p] != std::byte{0}) {
          fail(label_ + name + ": nonzero padding at " + hex(p - base_));
        }
      }
    }
    pos = whole ? off + length : end;
    const auto first = bytes_.begin() + static_cast<std::ptrdiff_t>(base_ + off);
    return UvdBytes(first, first + static_cast<std::ptrdiff_t>(length));
  }

  void zero(const std::string& name, std::uint64_t off, std::uint64_t len) const {
    for (std::uint64_t p = base_ + off; p < base_ + off + len; ++p) {
      if (bytes_[p] != std::byte{0}) {
        fail(label_ + name + ": nonzero at " + hex(p - base_));
      }
    }
  }

private:
  void need(std::uint64_t o, std::uint64_t size) const {
    if (base_ + o + size > bytes_.size()) {
      fail(label_ + "read at " + hex(o) + " runs past the end");
    }
  }

  std::span<const std::byte> bytes_;
  std::uint64_t base_;
  std::uint64_t limit_;
  std::string label_;
};

UvdKdBytes parse_kd(Reader& r, std::uint32_t word, std::uint32_t node_off, std::uint32_t leaf_map_off,
                    std::uint32_t split_count, std::uint32_t split_off, const std::string& prefix) {
  UvdKdBytes kd;
  kd.node_count = word >> 5u;
  kd.map_width = word & 31u;
  if (kd.node_count % 2 == 0) {
    fail(prefix + ": even node count " + std::to_string(kd.node_count));
  }
  kd.nodes = r.take(prefix + ".nodes", node_off, static_cast<std::int64_t>(uvd_node_region_bytes(kd.node_count)));
  kd.splits = r.take(prefix + ".splits", split_off, 4 * static_cast<std::int64_t>(split_count));
  kd.leaf_map = r.take(prefix + ".leafMap", leaf_map_off,
                       kd.map_width != 0 ? static_cast<std::int64_t>(uvd_leaf_map_bytes(kd.node_count, kd.map_width)) : 0);
  return kd;
}

UvdTileBytes parse_tile(std::span<const std::byte> bytes, std::uint64_t at, std::uint64_t limit, std::size_t slot) {
  Reader r(bytes, at, limit, "tile slot " + std::to_string(slot) + ": ");
  const std::uint32_t word = r.u32(0x2c);
  const std::uint32_t size = word >> 8u;
  const bool leaf = (word & 1u) == 1u;
  if (size < k_uvd_tile_header_bytes || size % 16 != 0) {
    fail(r.label() + "size " + std::to_string(size));
  }
  if (at + size > limit) {
    fail(r.label() + "size " + std::to_string(size) + " runs past the end");
  }
  r.set_limit(at + size);
  const std::uint32_t cell_count = r.u16(0x34);
  if (r.u32(0x38) != k_uvd_tile_header_bytes) {
    fail(r.label() + "cells at " + hex(r.u32(0x38)));
  }
  r.pos = k_uvd_tile_header_bytes;
  UvdTileBytes tile;
  for (std::size_t k = 0; k < 6; ++k) tile.box[k] = r.f32(4 * k);
  tile.leaf = leaf;
  tile.flags = (word & 0xffu) >> 1u;
  tile.expand = r.f32(0x30);
  tile.cluster_count = r.u16(0x36);
  tile.cells = r.take("cells", k_uvd_tile_header_bytes, 36 * static_cast<std::int64_t>(cell_count));
  const std::uint32_t plane_count = r.u32(0x4c);
  const std::uint32_t bsp_count = r.u32(0x44);
  const std::uint64_t next_after_portals = r.u32(0x48) != 0 ? r.u32(0x48) : (leaf ? r.u32(0x1c) : size);
  const std::uint32_t portal_off = r.u32(0x3c);
  if (portal_off != r.pos) {
    fail(r.label() + "portals at " + hex(portal_off) + ", expected " + hex(r.pos));
  }
  tile.portals = r.take("portals", portal_off, static_cast<std::int64_t>(next_after_portals) - static_cast<std::int64_t>(portal_off), true);
  tile.planes = r.take("planes", r.u32(0x48), 16 * static_cast<std::int64_t>(plane_count));
  if (leaf) {
    tile.kd = parse_kd(r, r.u32(0x18), r.u32(0x1c), r.u32(0x20), r.u32(0x24), r.u32(0x28), r.label() + "kd");
  } else {
    r.zero("kd descriptor", 0x18, 0x14);
  }
  tile.bsp = r.take("bsp", r.u32(0x40), 8 * static_cast<std::int64_t>(bsp_count));
  if (r.pos != size) {
    fail(r.label() + "regions end at " + hex(r.pos) + ", size field " + hex(size));
  }
  return tile;
}

struct Start {
  std::uint64_t at;
  char kind;
  std::size_t i;
};

void parse_child(UvdTileModel& model, std::span<const std::byte> bytes, Reader& r, const UvdBytes& row_bytes) {
  const std::uint32_t child_off = r.u32(0xa8);
  const std::uint32_t count = r.u32(0xac);
  if (child_off != r.pos) {
    fail("child block at " + hex(child_off) + ", expected " + hex(r.pos));
  }
  const std::uint64_t body_start = align16(static_cast<std::uint64_t>(child_off) + 20ull * count);
  if (body_start > bytes.size()) {
    fail("child descriptors run past the end");
  }
  std::vector<std::optional<std::array<std::uint32_t, 5>>> descs(count);
  std::vector<Start> starts;
  for (std::uint32_t i = 0; i < count; ++i) {
    const std::uint64_t d = child_off + 20ull * i;
    std::array<std::uint32_t, 5> v{};
    for (std::size_t k = 0; k < 5; ++k) v[k] = rd32(bytes, d + 4 * k);
    if (v[0] == 0) {
      if (v[1] != 0 || v[2] != 0 || v[3] != 0 || v[4] != 0) {
        fail("child descriptor " + std::to_string(i) + ": empty tree with offsets");
      }
      continue;
    }
    starts.push_back({v[1], 'T', i});
    descs[i] = v;
  }
  const std::size_t row_count = row_bytes.size() / 16;
  model.child.rows.assign(row_count, UvdLeafRowBytes{});
  for (std::size_t k = 0; k < row_count; ++k) {
    std::array<std::uint32_t, 4> w{};
    for (std::size_t j = 0; j < 4; ++j) w[j] = rd32(row_bytes, 16 * k + 4 * j);
    model.child.rows[k].words = {w[0], w[2], w[3]};
    if (w[1] != 0) {
      starts.push_back({w[1], 'B', k});
    }
  }
  std::stable_sort(starts.begin(), starts.end(), [](const Start& a, const Start& b) { return a.at < b.at; });
  model.child.trees.assign(count, std::nullopt);
  Reader rd(bytes, 0, bytes.size(), "child: ");
  rd.pos = body_start;
  for (std::size_t idx = 0; idx < starts.size(); ++idx) {
    const Start& s = starts[idx];
    if (s.kind == 'T') {
      const auto& t = *descs[s.i];
      model.child.trees[s.i] = parse_kd(rd, t[0], t[1], t[2], t[3], t[4], "tree " + std::to_string(s.i));
      continue;
    }
    const std::uint64_t next = idx + 1 < starts.size() ? starts[idx + 1].at : bytes.size();
    model.child.rows[s.i].block = rd.take("block " + std::to_string(s.i), s.at, static_cast<std::int64_t>(next) - static_cast<std::int64_t>(s.at), true);
  }
  if (rd.pos != bytes.size()) {
    fail("child body ends at " + hex(rd.pos) + ", file ends at " + hex(bytes.size()));
  }
  std::vector<std::size_t> tree_idx;
  for (std::size_t i = 0; i < model.child.trees.size(); ++i) {
    if (model.child.trees[i]) {
      tree_idx.push_back(i);
    }
  }
  std::size_t order = 0;
  for (const Start& s : starts) {
    if (s.kind == 'T') {
      ++order;
      continue;
    }
    model.child.rows[s.i].trees_before = static_cast<std::uint32_t>(order < tree_idx.size() ? tree_idx[order] : count);
  }
}

}  // namespace

UvdTileModel parse_uvd_tiles(std::span<const std::byte> bytes) {
  if (bytes.size() < k_uvd_tome_header_bytes) {
    fail("shorter than the 0x150-byte header");
  }
  Reader r(bytes, 0, bytes.size(), "");
  if (r.u32(0) != k_uvd_magic) {
    fail("bad magic");
  }
  if (r.u32(8) != bytes.size()) {
    fail("size field " + std::to_string(r.u32(8)) + " != " + std::to_string(bytes.size()));
  }
  if (bytes.size() % 16 != 0) {
    fail("size is not 16-aligned");
  }
  if (crc32c(bytes.subspan(8)) != r.u32(4)) {
    fail("crc mismatch");
  }
  std::uint64_t banner_end = k_uvd_banner_offset;
  while (banner_end < k_uvd_tome_header_bytes && bytes[banner_end] != std::byte{0}) ++banner_end;
  if (banner_end >= k_uvd_tome_header_bytes) {
    fail("banner has no NUL inside the header");
  }
  r.zero("after banner", banner_end, k_uvd_tome_header_bytes - banner_end);
  r.zero("reserved 0xb0", 0xb0, k_uvd_banner_offset - 0xb0);
  r.zero("reserved 0x34", 0x34, 4);
  r.zero("reserved 0x4c", 0x4c, 4);

  const std::uint32_t n = r.u32(0x90);
  if (n == 0) {
    fail("no tile slots");
  }
  if (r.u32(0x2c) >> 5u != n) {
    fail("top kd node count differs from the slot count");
  }
  UvdTileModel model;
  model.banner.assign(reinterpret_cast<const char*>(bytes.data() + k_uvd_banner_offset), banner_end - k_uvd_banner_offset);
  model.lod_base = r.f32(0x0c);
  model.reserved10 = r.u32(0x10);
  for (std::size_t a = 0; a < 3; ++a) {
    model.world_min[a] = r.f32(0x14 + 4 * a);
    model.world_max[a] = r.f32(0x20 + 4 * a);
  }
  model.path_bits = r.u32(0x94);
  r.pos = k_uvd_tome_header_bytes;
  if ((r.u32(0x2c) & 31u) != 0) {
    fail("top kd tree with a leaf map is not modelled");
  }
  model.top_kd.nodes = r.take("topKd.nodes", r.u32(0x30), static_cast<std::int64_t>(uvd_node_region_bytes(n)));
  model.top_kd.splits = r.take("topKd.splits", r.u32(0x3c), 4 * static_cast<std::int64_t>(r.u32(0x38)));
  model.slot_paths = r.take("slotPaths", r.u32(0x98), static_cast<std::int64_t>(uvd_slot_path_bytes(n, model.path_bits)));
  model.lod = r.take("lod", r.u32(0x9c), 4 * static_cast<std::int64_t>(n));
  model.cell_starts = r.take("cellStarts", r.u32(0x88), 4 * (static_cast<std::int64_t>(n) + 1));

  const std::uint32_t width_word = r.u32(0x54);
  if ((width_word >> 20u) != 0) {
    fail("list widths use more than 20 bits");
  }
  for (std::size_t k = 0; k < 4; ++k) model.widths[k] = (width_word >> (5 * k)) & 31u;
  const std::uint32_t objects = r.u32(0x40);
  model.run_list_a.count = r.u32(0x5c);
  model.run_list_a.bytes = r.take("runListA", r.u32(0x58),
                                  static_cast<std::int64_t>(uvd_run_list_bytes(model.run_list_a.count, model.widths[0] + model.widths[1])));
  model.run_list_b.count = r.u32(0x64);
  model.run_list_b.bytes = r.take("runListB", r.u32(0x60),
                                  static_cast<std::int64_t>(uvd_run_list_bytes(model.run_list_b.count, model.widths[2] + model.widths[3])));
  model.cluster_nodes = r.take("clusterNodes", r.u32(0x80), 20 * static_cast<std::int64_t>(r.u32(0x7c)));
  const std::uint32_t gate_count = r.u32(0x68);
  const std::int64_t after_portals = gate_count != 0 ? r.u32(0x70) : objects != 0 ? r.u32(0x44) : r.u32(0xa0);
  model.cluster_portals = r.take("clusterPortals", r.u32(0x84), r.u32(0x84) != 0 ? after_portals - static_cast<std::int64_t>(r.u32(0x84)) : 0, true);
  model.gates.count = gate_count;
  model.gates.records = r.take("gates.records", r.u32(0x70), 12 * static_cast<std::int64_t>(r.u32(0x74)));
  const std::int64_t after_gates = objects != 0 ? r.u32(0x44) : r.u32(0xa0);
  model.gates.lists = r.take("gates.lists", r.u32(0x78), r.u32(0x78) != 0 ? after_gates - static_cast<std::int64_t>(r.u32(0x78)) : 0, true);
  model.object_boxes = r.take("objectBoxes", r.u32(0x44), 24 * static_cast<std::int64_t>(objects));
  if (r.u32(0x48) != 0) {
    model.object_distances = r.take("objectDistances", r.u32(0x48), 32 * static_cast<std::int64_t>(objects));
  }
  model.object_ids = r.take("objectIds", r.u32(0x50), 4 * static_cast<std::int64_t>(objects));

  const std::uint32_t table_off = r.u32(0xa0);
  r.take("tileTable", table_off, 4 * static_cast<std::int64_t>(n));
  model.slots.assign(n, std::nullopt);
  std::uint32_t leaf_tiles = 0;
  for (std::uint32_t s = 0; s < n; ++s) {
    const std::uint32_t at = rd32(bytes, table_off + 4ull * s);
    if (at == 0) {
      continue;
    }
    if (at != r.pos) {
      fail("tile slot " + std::to_string(s) + ": at " + hex(at) + ", expected " + hex(r.pos));
    }
    UvdTileBytes tile = parse_tile(bytes, at, bytes.size(), s);
    if (tile.leaf) {
      ++leaf_tiles;
    }
    model.slots[s] = std::move(tile);
    r.pos = at + (rd32(bytes, at + 0x2c) >> 8u);
  }
  if (leaf_tiles != r.u32(0x8c)) {
    fail("leaf tile count " + std::to_string(r.u32(0x8c)) + " != tiles with the leaf flag " + std::to_string(leaf_tiles));
  }
  const std::uint32_t lm_off = r.u32(0xa4);
  model.gates.trailer = r.take("gates.trailer", r.u32(0x6c), gate_count != 0 ? static_cast<std::int64_t>(lm_off) - static_cast<std::int64_t>(r.u32(0x6c)) : 0, true);
  const UvdBytes row_bytes = r.take("leafMatch", lm_off, 16 * static_cast<std::int64_t>(leaf_tiles));
  parse_child(model, bytes, r, row_bytes);
  return model;
}

}  // namespace fo4::previs

namespace fo4::previs {
namespace {

struct Cell {
  std::int64_t x{0};
  std::int64_t y{0};
  std::int64_t z{0};

  auto operator<=>(const Cell&) const = default;
};

// Constraint: a level welds every vertex that falls in one cell onto that cell's first vertex, so it owns fewer vertices than the level below.
std::vector<std::uint32_t> weld_representatives(std::span<const float> positions, float cell_size,
                                               std::vector<std::uint32_t>& representative_of_vertex) {
  std::map<Cell, std::uint32_t> first_of_cell;
  std::vector<std::uint32_t> kept;
  const std::size_t vertices = positions.size() / 3u;
  representative_of_vertex.assign(vertices, 0u);
  for (std::size_t vertex = 0; vertex < vertices; ++vertex) {
    const Cell cell{
        static_cast<std::int64_t>(std::floor(positions[3 * vertex] / cell_size)),
        static_cast<std::int64_t>(std::floor(positions[3 * vertex + 1] / cell_size)),
        static_cast<std::int64_t>(std::floor(positions[3 * vertex + 2] / cell_size)),
    };
    const auto placed = first_of_cell.try_emplace(cell, static_cast<std::uint32_t>(vertex));
    if (placed.second) kept.push_back(static_cast<std::uint32_t>(vertex));
    representative_of_vertex[vertex] = placed.first->second;
  }
  return kept;
}

// Constraint: a welded level drops triangles that collapse onto one vertex and keeps one copy of each surviving triangle.
std::vector<std::uint16_t> remap_triangles(std::span<const std::uint16_t> indices,
                                           const std::vector<std::uint32_t>& kept,
                                           const std::vector<std::uint32_t>& representative_of_vertex) {
  std::map<std::uint32_t, std::uint16_t> local_of_vertex;
  for (std::size_t slot = 0; slot < kept.size(); ++slot) {
    local_of_vertex.emplace(kept[slot], static_cast<std::uint16_t>(slot));
  }
  std::vector<std::uint16_t> out;
  out.reserve(indices.size());
  std::map<std::array<std::uint16_t, 3>, bool> seen;
  for (std::size_t triangle = 0; triangle + 2 < indices.size(); triangle += 3) {
    const std::array<std::uint16_t, 3> corner{
        local_of_vertex.at(representative_of_vertex.at(indices[triangle])),
        local_of_vertex.at(representative_of_vertex.at(indices[triangle + 1])),
        local_of_vertex.at(representative_of_vertex.at(indices[triangle + 2])),
    };
    if (corner[0] == corner[1] || corner[1] == corner[2] || corner[0] == corner[2]) continue;
    if (!seen.emplace(corner, true).second) continue;
    out.insert(out.end(), corner.begin(), corner.end());
  }
  return out;
}

float extent_of(std::span<const float> positions) {
  if (positions.empty()) return 0.0f;
  float low[3] = {positions[0], positions[1], positions[2]};
  float high[3] = {positions[0], positions[1], positions[2]};
  for (std::size_t i = 0; i + 2 < positions.size(); i += 3) {
    for (std::size_t axis = 0; axis < 3; ++axis) {
      low[axis] = std::min(low[axis], positions[i + axis]);
      high[axis] = std::max(high[axis], positions[i + axis]);
    }
  }
  return std::max({high[0] - low[0], high[1] - low[1], high[2] - low[2]});
}

void validate_mesh_inputs(std::span<const float> positions, std::span<const std::uint16_t> indices,
                          bool require_triangles) {
  if (positions.size() % 3u != 0) throw std::invalid_argument("a LOD level needs xyz positions");
  if (indices.size() % 3u != 0 || (require_triangles && indices.empty())) {
    throw std::invalid_argument("a LOD level needs whole triangles");
  }
  const std::size_t vertices = positions.size() / 3u;
  if (require_triangles && (vertices == 0 || vertices > 65535u)) {
    throw std::invalid_argument("a LOD level needs u16 vertices");
  }
  for (const auto index : indices) {
    if (index >= vertices) throw std::invalid_argument("a triangle index runs past the vertex list");
  }
}

}  // namespace

float mean_edge_length(std::span<const float> positions, std::span<const std::uint16_t> indices) {
  validate_mesh_inputs(positions, indices, false);
  double total = 0.0;
  std::size_t edges = 0;
  for (std::size_t triangle = 0; triangle + 2 < indices.size(); triangle += 3) {
    for (std::size_t edge = 0; edge < 3; ++edge) {
      const auto from = 3u * static_cast<std::size_t>(indices[triangle + edge]);
      const auto to = 3u * static_cast<std::size_t>(indices[triangle + (edge + 1) % 3]);
      const double dx = static_cast<double>(positions[from]) - static_cast<double>(positions[to]);
      const double dy = static_cast<double>(positions[from + 1]) - static_cast<double>(positions[to + 1]);
      const double dz = static_cast<double>(positions[from + 2]) - static_cast<double>(positions[to + 2]);
      total += std::sqrt(dx * dx + dy * dy + dz * dz);
      ++edges;
    }
  }
  return edges == 0 ? 0.0f : static_cast<float>(total / static_cast<double>(edges));
}

float edge_percentile(std::span<const float> positions, std::span<const std::uint16_t> indices, float percentile) {
  validate_mesh_inputs(positions, indices, false);
  std::vector<float> lengths;
  lengths.reserve(indices.size());
  for (std::size_t triangle = 0; triangle + 2 < indices.size(); triangle += 3) {
    for (std::size_t edge = 0; edge < 3; ++edge) {
      const auto from = 3u * static_cast<std::size_t>(indices[triangle + edge]);
      const auto to = 3u * static_cast<std::size_t>(indices[triangle + (edge + 1) % 3]);
      const double dx = static_cast<double>(positions[from]) - static_cast<double>(positions[to]);
      const double dy = static_cast<double>(positions[from + 1]) - static_cast<double>(positions[to + 1]);
      const double dz = static_cast<double>(positions[from + 2]) - static_cast<double>(positions[to + 2]);
      lengths.push_back(static_cast<float>(std::sqrt(dx * dx + dy * dy + dz * dz)));
    }
  }
  if (lengths.empty()) return 0.0f;
  std::sort(lengths.begin(), lengths.end());
  const auto slot = static_cast<std::size_t>(std::clamp(percentile, 0.0f, 1.0f) * static_cast<float>(lengths.size() - 1));
  return lengths[slot];
}


LodLevels reduce_mesh_levels_with_cells(std::span<const float> positions,
                                                 std::span<const std::uint16_t> indices,
                                                 const LodWeldCells& cells) {
  validate_mesh_inputs(positions, indices, true);
  const std::size_t vertices = positions.size() / 3u;

  LodLevels levels;
  levels[0].kept_vertices.resize(vertices);
  for (std::size_t vertex = 0; vertex < vertices; ++vertex) {
    levels[0].kept_vertices[vertex] = static_cast<std::uint32_t>(vertex);
  }
  levels[0].triangles.assign(indices.begin(), indices.end());

  const std::array<float, k_previs_lod_levels> cell{cells.level1, cells.level2};
  for (std::size_t level = 1; level < k_previs_lod_levels; ++level) {
    if (!(cell[level - 1] > 0.0f)) continue;
    std::vector<std::uint32_t> representative_of_vertex;
    auto kept = weld_representatives(positions, cell[level - 1], representative_of_vertex);
    if (kept.size() >= vertices || kept.size() < 3) continue;
    auto triangles = remap_triangles(indices, kept, representative_of_vertex);
    if (triangles.empty()) continue;
    levels[level].kept_vertices = std::move(kept);
    levels[level].triangles = std::move(triangles);
  }
  return levels;
}

LodLevels reduce_mesh_levels(std::span<const float> positions, std::span<const std::uint16_t> indices) {
  validate_mesh_inputs(positions, indices, true);
  const auto edge = mean_edge_length(positions, indices);
  const LodWeldCells cells = edge > 0.0f ? LodWeldCells{k_previs_lod1_edge_factor * edge, k_previs_lod2_edge_factor * edge}
                                        : LodWeldCells{};
  return reduce_mesh_levels_with_cells(positions, indices, cells);
}

namespace {

// Constraint: a wider cell can only merge more vertices, so the kept triangle count never rises with the cell.
std::size_t welded_triangles(std::span<const float> positions, std::span<const std::uint16_t> indices, float cell_size) {
  std::vector<std::uint32_t> representative_of_vertex;
  const auto kept = weld_representatives(positions, cell_size, representative_of_vertex);
  return remap_triangles(indices, kept, representative_of_vertex).size() / 3u;
}

// Constraint: remap can drop duplicate triangles, so a kept count is not monotone in the cell and the solve scans then brackets.
float solve_cell_for_triangles(std::span<const float> positions, std::span<const std::uint16_t> indices,
                               std::size_t wanted_triangles) {
  const auto extent = extent_of(positions);
  if (!(extent > 0.0f) || wanted_triangles == 0) return 0.0f;
  const float fine = extent * 1.0e-4f;
  constexpr int k_samples = 96;
  const double span = static_cast<double>(extent) / static_cast<double>(fine);
  float best_cell = fine;
  std::size_t best_error = SIZE_MAX;
  bool best_at_least = false;
  float bracket_fine = -1.0f;
  float bracket_coarse = -1.0f;
  bool previous_kept_more = false;
  const auto consider = [&](float cell) {
    const auto count = welded_triangles(positions, indices, cell);
    const auto error = count > wanted_triangles ? count - wanted_triangles : wanted_triangles - count;
    // Constraint: an equal miss is settled toward keeping more, so a solver never coarsens a level past its object's ratio.
    if (error < best_error || (error == best_error && count >= wanted_triangles && !best_at_least)) {
      best_error = error;
      best_cell = cell;
      best_at_least = count >= wanted_triangles;
    }
  };
  for (int sample = 0; sample <= k_samples; ++sample) {
    const auto cell = static_cast<float>(static_cast<double>(fine) * std::pow(span, static_cast<double>(sample) / k_samples));
    const auto count = welded_triangles(positions, indices, cell);
    consider(cell);
    if (count >= wanted_triangles) {
      bracket_fine = cell;
      previous_kept_more = true;
    } else if (previous_kept_more) {
      bracket_coarse = cell;
      previous_kept_more = false;
      float low = bracket_fine;
      float high = bracket_coarse;
      for (int step = 0; step < 32; ++step) {
        const float mid = 0.5f * (low + high);
        consider(mid);
        if (welded_triangles(positions, indices, mid) >= wanted_triangles) {
          low = mid;
        } else {
          high = mid;
        }
      }
      // Constraint: the count is not monotone in the cell, so the bracketing interval is swept densely before it is trusted.
      constexpr int k_dense = 256;
      for (int step = 0; step <= k_dense; ++step) {
        consider(bracket_fine + (bracket_coarse - bracket_fine) * (static_cast<float>(step) / k_dense));
      }
    }
  }
  // Constraint: the ratio band a shipped object lives in is narrow, so it is swept at a resolution the geometric scan cannot reach.
  const auto edge = mean_edge_length(positions, indices);
  if (edge > 0.0f) {
    constexpr int k_band = 512;
    for (int step = 0; step <= k_band; ++step) {
      consider(edge * (0.5f + 2.5f * (static_cast<float>(step) / k_band)));
    }
  }
  // Constraint: every sweep above lands on its own step, so the winning cell is refined before it is returned.
  const float centre = best_cell;
  constexpr int k_refine = 64;
  for (int step = 0; step <= k_refine; ++step) {
    consider(centre * (0.9f + 0.2f * (static_cast<float>(step) / k_refine)));
  }
  return best_cell;
}

// Constraint: a target is a fraction of level 0, so a fraction outside (0,1) names no reduction at that level.
bool target_names_reduction(float ratio) { return ratio > 0.0f && ratio < 1.0f; }

// Constraint: a requested fraction rounds to a triangle count held between one triangle and level 0's count.
std::size_t target_triangle_count(std::size_t triangles, float ratio) {
  const auto count = static_cast<std::size_t>(std::lround(static_cast<double>(ratio) * static_cast<double>(triangles)));
  return std::min<std::size_t>(std::max<std::size_t>(count, 1u), triangles);
}

}  // namespace

std::array<float, k_previs_lod_levels> lod_triangle_ratios(const LodLevels& levels) {
  std::array<float, k_previs_lod_levels> ratios{};
  const auto base = levels[0].triangles.size() / 3u;
  if (base == 0) return ratios;
  for (std::size_t level = 0; level < ratios.size(); ++level) {
    ratios[level] = static_cast<float>(levels[level].triangles.size() / 3u) / static_cast<float>(base);
  }
  return ratios;
}

LodWeldCells solve_lod_weld_cells(std::span<const float> positions, std::span<const std::uint16_t> indices,
                                  const LodLevelTarget& target) {
  validate_mesh_inputs(positions, indices, true);
  const auto triangles = indices.size() / 3u;
  LodWeldCells cells{};
  if (target_names_reduction(target.level1)) {
    cells.level1 = solve_cell_for_triangles(positions, indices, target_triangle_count(triangles, target.level1));
  }
  if (target_names_reduction(target.level2)) {
    cells.level2 = solve_cell_for_triangles(positions, indices, target_triangle_count(triangles, target.level2));
  }
  return cells;
}

LodLevels reduce_mesh_levels_to_target(std::span<const float> positions, std::span<const std::uint16_t> indices,
                                       const LodLevelTarget& target) {
  validate_mesh_inputs(positions, indices, true);
  // Constraint: a pair that names no reduction on either level leaves the measured edge rule standing.
  if (!target_names_reduction(target.level1) && !target_names_reduction(target.level2)) {
    return reduce_mesh_levels(positions, indices);
  }
  // Constraint: each level is solved on its own ratio, so a pinned pair is honored even when level 1 keeps more triangles than level 2.
  return reduce_mesh_levels_with_cells(positions, indices, solve_lod_weld_cells(positions, indices, target));
}

std::optional<PackedLodLevels> pack_lod_levels(const LodLevels& levels, std::span<const std::byte> vertices,
                                               std::size_t stride) {
  if (stride == 0 || vertices.empty() || vertices.size() % stride != 0) return std::nullopt;
  const auto available = vertices.size() / stride;
  if (available == 0 || available > 65535u) return std::nullopt;
  std::array<std::uint32_t, k_previs_lod_levels> counts{};
  std::uint32_t total = 0;
  for (std::size_t level = 0; level < counts.size(); ++level) {
    counts[level] = static_cast<std::uint32_t>(levels[level].kept_vertices.size());
    total += counts[level];
  }
  while (total > 65535u) {
    std::size_t dropped = counts.size();
    for (std::size_t level = counts.size(); level-- > 1;) {
      if (counts[level] != 0) {
        dropped = level;
        break;
      }
    }
    if (dropped == counts.size()) return std::nullopt;
    total -= counts[dropped];
    counts[dropped] = 0;
  }
  if (total == 0) return std::nullopt;
  PackedLodLevels packed;
  packed.vertices.reserve(static_cast<std::size_t>(total) * stride);
  for (std::size_t level = 0; level < counts.size(); ++level) {
    if (counts[level] == 0) continue;
    for (const auto vertex : levels[level].kept_vertices) {
      if (vertex >= available) return std::nullopt;
      const auto begin = vertices.begin() +
                         static_cast<std::ptrdiff_t>(static_cast<std::size_t>(vertex) * stride);
      packed.vertices.insert(packed.vertices.end(), begin, begin + static_cast<std::ptrdiff_t>(stride));
    }
  }
  std::array<std::uint32_t, k_previs_lod_levels> offsets{};
  std::uint32_t next = 0;
  for (std::size_t level = 0; level < offsets.size(); ++level) {
    offsets[level] = next;
    next += counts[level];
  }
  const auto shifted = [](const std::vector<std::uint16_t>& triangles, std::uint32_t base) {
    std::vector<std::uint16_t> out;
    out.reserve(triangles.size());
    for (const auto index : triangles) out.push_back(static_cast<std::uint16_t>(index + base));
    return out;
  };
  packed.indices = shifted(levels[0].triangles, offsets[0]);
  for (std::size_t level = 1; level < counts.size(); ++level) {
    if (counts[level] == 0) continue;
    packed.higher_lod_indices[level - 1] = shifted(levels[level].triangles, offsets[level]);
  }
  packed.vertex_count = total;
  packed.level_vertex_count = counts;
  return packed;
}

}  // namespace fo4::previs
