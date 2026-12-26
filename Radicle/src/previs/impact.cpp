#include "fo4/previs/detect.hpp"
#include "fo4/core/signature.hpp"
#include "fo4/schema/form_link_mixed.hpp"
#include <algorithm>
#include <exception>
#include <map>
#include <set>
#include <utility>
#include "fo4/previs/uvd.hpp"
#include "uvd_tile_internal.hpp"
#include <limits>
#include <string>

namespace fo4::previs {

std::string_view to_string(ImpactCertainty certainty) noexcept {
  return certainty == ImpactCertainty::loses ? "loses" : "may";
}

namespace {

bool is_cell_rule(PrevisIssue code) {
  return code == PrevisIssue::pcmb_stale || code == PrevisIssue::visi_stale ||
         code == PrevisIssue::previs_disabled_by_override ||
         code == PrevisIssue::pcmb_dropped_by_override;
}

struct CellState {
  const env::RecordRef* winner{nullptr};
  bool has_previs{false};
  std::set<FormKey> combined;
  std::vector<std::string> detected;
  std::vector<OverrideRuleHit> reference_hits;
};

CellState read_cell(const env::Environment& env, const FormKey& cell) {
  CellState state;
  state.winner = env.winner(cell);
  if (state.winner == nullptr || state.winner->record == nullptr) return state;
  const auto diagnosis = diagnose_winning_cell(env, *state.winner, LoadOrderIndexes{});
  state.has_previs = diagnosis.input.has_pcmb || diagnosis.input.has_visi;
  std::set<PrevisIssue> reported;
  for (const auto& issue : diagnosis.status.outdated_issues) {
    if (is_cell_rule(issue.code)) state.detected.emplace_back(to_string(issue.code));
    reported.insert(issue.code);
  }
  for (const auto& hit : diagnosis.input.override_rule_hits) {
    if (reported.contains(hit.code)) state.reference_hits.push_back(hit);
  }
  try {
    if (const auto index = decode_combined_index(env, *state.winner)) {
      for (const auto& entry : index->refs) state.combined.insert(entry.ref);
    }
  } catch (const std::exception&) {
    state.combined.clear();
  }
  return state;
}

void add_reason(PrevisImpactCell& entry, std::string reason) {
  if (std::find(entry.reasons.begin(), entry.reasons.end(), reason) == entry.reasons.end()) {
    entry.reasons.push_back(std::move(reason));
  }
}

}  // namespace

std::vector<PrevisImpactCell> previs_impact(const env::Environment& env, std::size_t plugin,
                                            const std::optional<FormKey>& only_cell) {
  std::map<FormKey, PrevisImpactCell> hits;
  std::map<FormKey, CellState> states;
  for (const auto* ref : env.plugin_records(plugin)) {
    if (ref == nullptr || ref->record == nullptr) continue;
    const auto signature = ref->record->header.signature;
    const bool is_cell = signature == sig_cell;
    const bool is_land = signature == sig_land;
    if (!is_cell && !is_land && !is_placed_reference_signature(signature)) continue;
    const auto home = is_cell ? std::optional<FormKey>(ref->record->form_key) : env.cell_of(*ref);
    if (!home || (only_cell && *home != *only_cell)) continue;
    auto state = states.find(*home);
    if (state == states.end()) state = states.emplace(*home, read_cell(env, *home)).first;
    if (state->second.winner == nullptr) continue;

    std::vector<std::pair<std::string, ImpactCertainty>> found;
    if (state->second.winner->plugin == plugin) {
      for (const auto& code : state->second.detected) found.emplace_back(code, ImpactCertainty::loses);
    }
    const bool precombined = !is_cell && state->second.combined.contains(ref->record->form_key);
    if (precombined || is_land) {
      for (const auto& hit : state->second.reference_hits) {
        if (hit.plugin != plugin || hit.record != ref->record->form_key) continue;
        found.emplace_back(std::string(to_string(hit.code)), ImpactCertainty::loses);
      }
    }
    if (state->second.has_previs && !is_cell) {
      if (is_land) {
        found.emplace_back("land_edited", ImpactCertainty::may);
      } else if (precombined) {
        found.emplace_back("precombined_reference_edited", ImpactCertainty::may);
      } else {
        found.emplace_back("child_record_changed", ImpactCertainty::may);
      }
    }
    if (found.empty()) continue;
    auto [slot, inserted] = hits.try_emplace(*home);
    if (inserted) slot->second.cell = *home;
    ++slot->second.edited;
    for (auto& [reason, certainty] : found) {
      add_reason(slot->second, std::move(reason));
      if (certainty == ImpactCertainty::loses) slot->second.certainty = ImpactCertainty::loses;
    }
  }

  std::set<FormKey> roots;
  for (const auto& [cell, entry] : hits) {
    const auto& state = states.at(cell);
    if (!state.has_previs) continue;
    try {
      roots.insert(env::decode_previs_root(env, *state.winner).root.value_or(cell));
    } catch (const std::exception&) {
      roots.insert(cell);
    }
  }
  if (!roots.empty()) {
    for (const auto* winner : env.winners_of(sig_cell)) {
      if (winner == nullptr || winner->record == nullptr) continue;
      const auto& key = winner->record->form_key;
      if (hits.contains(key) || (only_cell && *only_cell == key)) continue;
      FormKey root = key;
      try {
        root = env::decode_previs_root(env, *winner).root.value_or(key);
      } catch (const std::exception&) {
        continue;
      }
      if (!roots.contains(root)) continue;
      PrevisImpactCell neighbour;
      neighbour.cell = key;
      neighbour.reasons.push_back("shares_cluster_tome:" + root.to_string());
      hits.emplace(key, std::move(neighbour));
    }
  }

  std::vector<PrevisImpactCell> out;
  out.reserve(hits.size());
  for (auto& [cell, entry] : hits) out.push_back(std::move(entry));
  return out;
}

}  // namespace fo4::previs

namespace fo4::previs {

using namespace detail;

namespace {

constexpr std::size_t k_cell_bytes = 36;
constexpr std::size_t k_portal_bytes = 16;
constexpr std::size_t k_plane_bytes = 16;
constexpr std::size_t k_bsp_bytes = 8;

void require_whole(const UvdBytes& bytes, std::size_t unit, const char* label) {
  if (bytes.size() % unit != 0) {
    fail(std::string(label) + " is not a whole number of " + std::to_string(unit) + "-byte records");
  }
}

std::vector<UvdCell> decode_cells(const UvdBytes& buf) {
  require_whole(buf, k_cell_bytes, "cells");
  std::vector<UvdCell> cells(buf.size() / k_cell_bytes);
  for (std::size_t i = 0; i < cells.size(); ++i) {
    const std::size_t o = i * k_cell_bytes;
    const auto q = [&](std::size_t k) { return rd16(buf, o + 24 + 2 * k); };
    UvdCell& c = cells[i];
    c.portal_start = rd32(buf, o);
    c.portal_count = rd32(buf, o + 4);
    c.list_start = rd32(buf, o + 8);
    c.list_count = rd32(buf, o + 12);
    c.cluster = rd32(buf, o + 16);
    c.tag = rd32(buf, o + 20);
    c.x = {q(0), q(5)};
    c.y = {q(1), q(2)};
    c.z = {q(3), q(4)};
  }
  return cells;
}

UvdBytes encode_cells(const std::vector<UvdCell>& cells) {
  UvdBytes buf(k_cell_bytes * cells.size(), std::byte{0});
  for (std::size_t i = 0; i < cells.size(); ++i) {
    const std::size_t o = i * k_cell_bytes;
    const UvdCell& c = cells[i];
    const std::array<std::uint32_t, 6> words{c.portal_start, c.portal_count, c.list_start, c.list_count, c.cluster, c.tag};
    for (std::size_t k = 0; k < 6; ++k) wr32(buf, o + 4 * k, words[k]);
    const std::array<std::uint16_t, 6> box{c.x[0], c.y[0], c.y[1], c.z[0], c.z[1], c.x[1]};
    for (std::size_t k = 0; k < 6; ++k) wr16(buf, o + 24 + 2 * k, box[k]);
  }
  return buf;
}

std::vector<UvdPortal> decode_portals(const UvdBytes& buf) {
  require_whole(buf, k_portal_bytes, "portals");
  std::vector<UvdPortal> portals(buf.size() / k_portal_bytes);
  for (std::size_t i = 0; i < portals.size(); ++i) {
    const std::size_t o = i * k_portal_bytes;
    const std::uint32_t link = rd32(buf, o);
    const std::uint32_t r0 = rd32(buf, o + 8);
    const std::uint32_t r1 = rd32(buf, o + 12);
    UvdPortal& p = portals[i];
    p.target = link & k_uvd_outside_target;
    p.hier = (link >> 26u) & 1u;
    p.door = (link >> 27u) & 1u;
    p.outside = (link >> 28u) & 1u;
    p.face = link >> 29u;
    p.plane = rd16(buf, o + 4);
    p.target_cell = rd16(buf, o + 6);
    p.rect0 = {static_cast<std::uint16_t>(r0 >> 16u), static_cast<std::uint16_t>(r0 & 0xffffu)};
    p.rect1 = {static_cast<std::uint16_t>(r1 >> 16u), static_cast<std::uint16_t>(r1 & 0xffffu)};
  }
  return portals;
}

UvdBytes encode_portals(const std::vector<UvdPortal>& portals) {
  UvdBytes buf(k_portal_bytes * portals.size(), std::byte{0});
  for (std::size_t i = 0; i < portals.size(); ++i) {
    const std::size_t o = i * k_portal_bytes;
    const UvdPortal& p = portals[i];
    if (p.target > k_uvd_outside_target || p.hier > 1 || p.door > 1 || p.outside > 1 || p.face > 7) {
      fail("model: portal field wider than its bits");
    }
    wr32(buf, o, p.target | (p.hier << 26u) | (p.door << 27u) | (p.outside << 28u) | (p.face << 29u));
    wr16(buf, o + 4, p.plane);
    wr16(buf, o + 6, p.target_cell);
    wr32(buf, o + 8, (static_cast<std::uint32_t>(p.rect0[0]) << 16u) | p.rect0[1]);
    wr32(buf, o + 12, (static_cast<std::uint32_t>(p.rect1[0]) << 16u) | p.rect1[1]);
  }
  return buf;
}

std::vector<UvdPlane> decode_planes(const UvdBytes& buf) {
  require_whole(buf, k_plane_bytes, "planes");
  std::vector<UvdPlane> planes(buf.size() / k_plane_bytes);
  for (std::size_t i = 0; i < planes.size(); ++i) {
    for (std::size_t k = 0; k < 4; ++k) planes[i][k] = rdf(buf, i * k_plane_bytes + 4 * k);
  }
  return planes;
}

UvdBytes encode_planes(const std::vector<UvdPlane>& planes) {
  UvdBytes buf(k_plane_bytes * planes.size(), std::byte{0});
  for (std::size_t i = 0; i < planes.size(); ++i) {
    for (std::size_t k = 0; k < 4; ++k) wrf(buf, i * k_plane_bytes + 4 * k, planes[i][k]);
  }
  return buf;
}

std::vector<UvdBspNode> decode_bsp(const UvdBytes& buf) {
  require_whole(buf, k_bsp_bytes, "bsp");
  std::vector<UvdBspNode> nodes(buf.size() / k_bsp_bytes);
  for (std::size_t i = 0; i < nodes.size(); ++i) {
    const std::size_t o = i * k_bsp_bytes;
    const std::uint32_t word = rd32(buf, o);
    nodes[i].low_is_cell = (word >> 30u) & 1u;
    nodes[i].high_is_cell = word >> 31u;
    nodes[i].plane = word & 0x3fffffffu;
    nodes[i].low = rd16(buf, o + 4);
    nodes[i].high = rd16(buf, o + 6);
  }
  return nodes;
}

UvdBytes encode_bsp(const std::vector<UvdBspNode>& nodes) {
  UvdBytes buf(k_bsp_bytes * nodes.size(), std::byte{0});
  for (std::size_t i = 0; i < nodes.size(); ++i) {
    const UvdBspNode& n = nodes[i];
    if (n.plane > 0x3fffffffu || n.low_is_cell > 1 || n.high_is_cell > 1) {
      fail("model: bsp field wider than its bits");
    }
    wr32(buf, i * k_bsp_bytes, n.plane | (n.low_is_cell << 30u) | (n.high_is_cell << 31u));
    wr16(buf, i * k_bsp_bytes + 4, n.low);
    wr16(buf, i * k_bsp_bytes + 6, n.high);
  }
  return buf;
}

}  // namespace

UvdBytes encode_uvd_nodes(std::span<const std::uint8_t> symbols) {
  const std::size_t n = symbols.size();
  UvdBytes out(uvd_node_region_bytes(n), std::byte{0});
  std::vector<std::uint32_t> before(n + 1, 0);
  for (std::size_t i = 0; i < n; ++i) {
    if (symbols[i] > 3) {
      fail("model: kd symbol above 3");
    }
    out[i >> 2u] |= static_cast<std::byte>(static_cast<unsigned>(symbols[i]) << ((i & 3u) * 2u));
    before[i + 1] = before[i] + (symbols[i] != 3 ? 1u : 0u);
  }
  std::uint64_t pos = align4((2 * n + 7) / 8);
  const std::size_t supers = n / 256;
  for (std::size_t k = 1; k <= supers; ++k) {
    if (before[256 * k] > 0xffffu) {
      fail("model: kd rank exceeds 16 bits");
    }
    wr16(out, pos + 2 * (k - 1), static_cast<std::uint16_t>(before[256 * k]));
  }
  pos += align4(2 * supers);
  for (std::size_t k = 1; k <= n / 16; ++k) {
    if (k % 16 != 0) {
      out[pos++] = static_cast<std::byte>(before[16 * k] - before[256 * (k / 16)]);
    }
  }
  return out;
}

std::vector<std::uint8_t> decode_uvd_symbols(std::span<const std::byte> nodes, std::size_t count) {
  if (nodes.size() < (count + 3) / 4) {
    fail("kd node region is shorter than its symbols");
  }
  std::vector<std::uint8_t> symbols(count);
  for (std::size_t i = 0; i < count; ++i) {
    symbols[i] = static_cast<std::uint8_t>((std::to_integer<unsigned>(nodes[i >> 2u]) >> ((i & 3u) * 2u)) & 3u);
  }
  return symbols;
}

UvdKd decode_uvd_kd(const UvdKdBytes& kd) {
  UvdKd d;
  d.node_count = kd.node_count;
  d.map_width = kd.map_width;
  d.symbols = decode_uvd_symbols(kd.nodes, kd.node_count);
  require_whole(kd.splits, 4, "kd splits");
  d.splits.resize(kd.splits.size() / 4);
  for (std::size_t i = 0; i < d.splits.size(); ++i) d.splits[i] = rdf(kd.splits, 4 * i);
  const std::uint64_t entries = kd.map_width != 0 ? (static_cast<std::uint64_t>(kd.node_count) + 1) / 2 : 0;
  if (kd.map_width != 0 && kd.leaf_map.size() < uvd_leaf_map_bytes(kd.node_count, kd.map_width)) {
    fail("kd leaf map is shorter than its entries");
  }
  d.entries.assign(entries, 0);
  for (std::uint64_t i = 0; i < entries; ++i) {
    std::uint32_t v = 0;
    for (std::uint32_t b = 0; b < kd.map_width; ++b) {
      const std::uint64_t bit = i * kd.map_width + b;
      v |= ((std::to_integer<std::uint32_t>(kd.leaf_map[bit >> 3u]) >> (bit & 7u)) & 1u) << b;
    }
    d.entries[i] = v;
  }
  return d;
}

UvdKdBytes encode_uvd_kd(const UvdKd& d) {
  UvdKdBytes kd;
  kd.node_count = d.node_count;
  kd.map_width = d.map_width;
  if (d.symbols.size() != d.node_count) {
    fail("model: kd symbol count differs from its node count");
  }
  if (d.map_width > 31) {
    fail("model: kd map width exceeds 31 bits");
  }
  const std::uint64_t want = d.map_width != 0 ? (static_cast<std::uint64_t>(d.node_count) + 1) / 2 : 0;
  if (d.entries.size() != want) {
    fail("model: kd leaf map entry count differs from its leaf count");
  }
  kd.splits.assign(4 * d.splits.size(), std::byte{0});
  for (std::size_t i = 0; i < d.splits.size(); ++i) wrf(kd.splits, 4 * i, d.splits[i]);
  kd.leaf_map.assign(d.map_width != 0 ? uvd_leaf_map_bytes(d.node_count, d.map_width) : 0, std::byte{0});
  for (std::size_t i = 0; i < d.entries.size(); ++i) {
    if (d.map_width < 32 && (d.entries[i] >> d.map_width) != 0) {
      fail("model: kd leaf map entry wider than the map width");
    }
    for (std::uint32_t b = 0; b < d.map_width; ++b) {
      if (((d.entries[i] >> b) & 1u) == 0) {
        continue;
      }
      const std::uint64_t bit = i * d.map_width + b;
      kd.leaf_map[bit >> 3u] |= static_cast<std::byte>(1u << (bit & 7u));
    }
  }
  kd.nodes = encode_uvd_nodes(d.symbols);
  return kd;
}

UvdKdWalk walk_uvd_kd(std::span<const std::uint8_t> symbols, std::span<const float> splits, const std::array<double, 3>& root_lo,
                      const std::array<double, 3>& root_hi, bool implicit_midpoint) {
  const std::size_t n = symbols.size();
  UvdKdWalk walk;
  walk.regions.push_back({root_lo, root_hi});
  walk.cuts.assign(n, std::nullopt);
  std::size_t next = 1;
  for (std::size_t i = 0; i < n; ++i) {
    if (symbols[i] == 3) {
      continue;
    }
    if (i >= walk.regions.size()) {
      return walk;
    }
    const UvdKdRegion r = walk.regions[i];
    const std::uint32_t a = symbols[i];
    const bool stored = i < splits.size();
    const double cut = stored ? static_cast<double>(splits[i]) : implicit_midpoint ? (r.lo[a] + r.hi[a]) / 2 : std::numeric_limits<double>::quiet_NaN();
    walk.cuts[i] = UvdKdCut{a, cut, stored};
    UvdKdRegion left = r;
    UvdKdRegion right = r;
    left.hi[a] = cut;
    right.lo[a] = cut;
    walk.regions.push_back(left);
    walk.regions.push_back(right);
    next += 2;
  }
  walk.ok = next == n;
  return walk;
}

UvdTileBody decode_uvd_tile(const UvdTileBytes& tile) {
  UvdTileBody d;
  d.box = tile.box;
  d.leaf = tile.leaf;
  d.flags = tile.flags;
  d.expand = tile.expand;
  d.cluster_count = tile.cluster_count;
  d.cells = decode_cells(tile.cells);
  d.portals = decode_portals(tile.portals);
  d.planes = decode_planes(tile.planes);
  d.bsp = decode_bsp(tile.bsp);
  if (tile.kd) {
    d.kd = decode_uvd_kd(*tile.kd);
  }
  return d;
}

UvdTileBytes encode_uvd_tile(const UvdTileBody& d) {
  UvdTileBytes tile;
  tile.box = d.box;
  tile.leaf = d.leaf;
  tile.flags = d.flags;
  tile.expand = d.expand;
  tile.cluster_count = d.cluster_count;
  tile.cells = encode_cells(d.cells);
  tile.portals = encode_portals(d.portals);
  tile.planes = encode_planes(d.planes);
  tile.bsp = encode_bsp(d.bsp);
  if (d.kd) {
    tile.kd = encode_uvd_kd(*d.kd);
  }
  return tile;
}

UvdBodies decode_uvd_bodies(const UvdTileModel& model) {
  UvdBodies bodies;
  bodies.slots.resize(model.slots.size());
  for (std::size_t i = 0; i < model.slots.size(); ++i) {
    if (model.slots[i]) {
      bodies.slots[i] = decode_uvd_tile(*model.slots[i]);
    }
  }
  return bodies;
}

UvdTileModel encode_uvd_bodies(const UvdBodies& bodies, const UvdTileModel& model) {
  UvdTileModel out = model;
  out.slots.assign(bodies.slots.size(), std::nullopt);
  for (std::size_t i = 0; i < bodies.slots.size(); ++i) {
    if (bodies.slots[i]) {
      out.slots[i] = encode_uvd_tile(*bodies.slots[i]);
    }
  }
  return out;
}

}  // namespace fo4::previs


// --- merged from uvd_tile_header.cpp ---
namespace fo4::previs {

using namespace detail;

namespace {

using RunPairs = std::vector<std::pair<std::uint32_t, std::uint32_t>>;

std::uint64_t read_packed_value(const UvdBytes& buf, std::uint64_t index, std::uint32_t width) {
  std::uint64_t v = 0;
  for (std::uint32_t b = 0; b < width; ++b) {
    const std::uint64_t bit = index * width + b;
    v |= ((std::to_integer<std::uint64_t>(buf[bit >> 3u]) >> (bit & 7u)) & 1u) << b;
  }
  return v;
}

void write_packed_value(UvdBytes& buf, std::uint64_t index, std::uint32_t width, std::uint64_t value) {
  for (std::uint32_t b = 0; b < width; ++b) {
    if (((value >> b) & 1u) == 0) {
      continue;
    }
    const std::uint64_t bit = index * width + b;
    buf[bit >> 3u] |= static_cast<std::byte>(1u << (bit & 7u));
  }
}

RunPairs decode_run(const UvdRunListBytes& list, std::uint32_t w0, std::uint32_t w1) {
  const std::uint32_t width = w0 + w1;
  if (static_cast<std::uint64_t>(list.count) * width > list.bytes.size() * 8ull) {
    fail("run list is shorter than its entries");
  }
  if (width == 0 && list.count != 0) {
    fail("run list with zero width and a nonzero count");
  }
  RunPairs pairs(list.count);
  for (std::uint32_t i = 0; i < list.count; ++i) {
    const std::uint64_t v = read_packed_value(list.bytes, i, width);
    pairs[i] = {static_cast<std::uint32_t>(v & ((std::uint64_t{1} << w0) - 1)), static_cast<std::uint32_t>(v >> w0)};
  }
  return pairs;
}

UvdRunListBytes encode_run(const RunPairs& entries, std::uint32_t w0, std::uint32_t w1) {
  UvdRunListBytes list;
  list.count = static_cast<std::uint32_t>(entries.size());
  list.bytes.assign(uvd_run_list_bytes(entries.size(), w0 + w1), std::byte{0});
  for (std::size_t i = 0; i < entries.size(); ++i) {
    if ((static_cast<std::uint64_t>(entries[i].first) >> w0) != 0 || (static_cast<std::uint64_t>(entries[i].second) >> w1) != 0) {
      fail("model: run list entry wider than its widths");
    }
    write_packed_value(list.bytes, i, w0 + w1, entries[i].first | (static_cast<std::uint64_t>(entries[i].second) << w0));
  }
  return list;
}

template <std::size_t N>
std::vector<std::array<float, N>> decode_floats(const UvdBytes& buf, std::size_t count, const char* label) {
  if (buf.size() < count * N * 4) {
    fail(std::string(label) + " is shorter than its records");
  }
  std::vector<std::array<float, N>> out(count);
  for (std::size_t i = 0; i < count; ++i) {
    for (std::size_t k = 0; k < N; ++k) out[i][k] = rdf(buf, 4 * (i * N + k));
  }
  return out;
}

template <std::size_t N>
UvdBytes encode_floats(const std::vector<std::array<float, N>>& records) {
  UvdBytes buf(records.size() * N * 4, std::byte{0});
  for (std::size_t i = 0; i < records.size(); ++i) {
    for (std::size_t k = 0; k < N; ++k) wrf(buf, 4 * (i * N + k), records[i][k]);
  }
  return buf;
}

}  // namespace

UvdSlotPaths uvd_slot_paths(std::span<const std::uint8_t> symbols) {
  const std::size_t n = symbols.size();
  std::vector<std::int64_t> parent(n, -1);
  std::vector<std::uint8_t> side(n, 0);
  std::size_t next = 1;
  for (std::size_t i = 0; i < n; ++i) {
    if (symbols[i] == 3) {
      continue;
    }
    if (next < n) {
      parent[next] = static_cast<std::int64_t>(i);
      side[next] = 0;
    }
    if (next + 1 < n) {
      parent[next + 1] = static_cast<std::int64_t>(i);
      side[next + 1] = 1;
    }
    next += 2;
  }
  std::vector<std::uint32_t> depth(n, 0);
  std::uint32_t max_depth = 0;
  for (std::size_t i = 0; i < n; ++i) {
    if (parent[i] >= 0) {
      depth[i] = depth[static_cast<std::size_t>(parent[i])] + 1;
    }
    max_depth = std::max(max_depth, depth[i]);
  }
  if (max_depth > 62) {
    fail("slot paths: a tree deeper than 62 levels");
  }
  UvdSlotPaths paths;
  paths.path_bits = max_depth + 1;
  paths.bytes.assign(uvd_slot_path_bytes(n, paths.path_bits), std::byte{0});
  std::vector<std::uint8_t> steps;
  for (std::size_t i = 0; i < n; ++i) {
    steps.clear();
    for (std::int64_t j = static_cast<std::int64_t>(i); parent[static_cast<std::size_t>(j)] >= 0; j = parent[static_cast<std::size_t>(j)]) {
      steps.push_back(side[static_cast<std::size_t>(j)]);
    }
    std::reverse(steps.begin(), steps.end());
    const std::uint32_t len = static_cast<std::uint32_t>(steps.size());
    std::uint64_t v = std::uint64_t{1} << (paths.path_bits - 1 - len);
    for (std::uint32_t k = 0; k < len; ++k) {
      if (steps[k] == 0) {
        v += std::uint64_t{1} << (paths.path_bits - len + k);
      }
    }
    write_packed_value(paths.bytes, i, paths.path_bits, v);
  }
  return paths;
}

UvdHeader decode_uvd_header(const UvdTileModel& model) {
  const std::size_t n = model.slots.size();
  if (model.object_boxes.size() % 24 != 0 || model.cluster_nodes.size() % 20 != 0 || model.gates.records.size() % 12 != 0) {
    fail("header regions are not whole records");
  }
  const std::size_t objects = model.object_boxes.size() / 24;
  UvdHeader h;
  h.banner = model.banner;
  h.lod_base = model.lod_base;
  h.reserved10 = model.reserved10;
  h.world_min = model.world_min;
  h.world_max = model.world_max;
  h.widths = model.widths;
  h.top_symbols = decode_uvd_symbols(model.top_kd.nodes, n);
  if (model.top_kd.splits.size() % 4 != 0) {
    fail("top kd splits are not whole floats");
  }
  h.top_splits.resize(model.top_kd.splits.size() / 4);
  for (std::size_t i = 0; i < h.top_splits.size(); ++i) h.top_splits[i] = rdf(model.top_kd.splits, 4 * i);
  h.lod.resize(n);
  for (std::size_t i = 0; i < n; ++i) h.lod[i] = rdf(model.lod, 4 * i);
  h.objects.boxes = decode_floats<6>(model.object_boxes, objects, "object boxes");
  if (model.object_distances) {
    h.objects.distances = decode_floats<8>(*model.object_distances, objects, "object distances");
  }
  h.objects.ids.resize(objects);
  if (model.object_ids.size() < 4 * objects) {
    fail("object ids are shorter than the object count");
  }
  for (std::size_t i = 0; i < objects; ++i) h.objects.ids[i] = rd32(model.object_ids, 4 * i);
  h.run_a = decode_run(model.run_list_a, model.widths[0], model.widths[1]);
  h.run_b = decode_run(model.run_list_b, model.widths[2], model.widths[3]);
  h.clusters.resize(model.cluster_nodes.size() / 20);
  for (std::size_t i = 0; i < h.clusters.size(); ++i) {
    const std::size_t o = 20 * i;
    const auto q = [&](std::size_t k) { return rd16(model.cluster_nodes, o + 8 + 2 * k); };
    UvdCluster& c = h.clusters[i];
    c.portal_start = rd32(model.cluster_nodes, o);
    c.portal_count = rd32(model.cluster_nodes, o + 4);
    c.x = {q(0), q(5)};
    c.y = {q(1), q(2)};
    c.z = {q(3), q(4)};
  }
  h.cluster_portals = model.cluster_portals;
  h.gates.count = model.gates.count;
  h.gates.records.resize(model.gates.records.size() / 12);
  for (std::size_t i = 0; i < h.gates.records.size(); ++i) {
    for (std::size_t k = 0; k < 3; ++k) h.gates.records[i][k] = rd32(model.gates.records, 12 * i + 4 * k);
  }
  h.gates.lists = model.gates.lists;
  h.gates.trailer = model.gates.trailer;
  h.child_trees.resize(model.child.trees.size());
  for (std::size_t i = 0; i < model.child.trees.size(); ++i) {
    if (model.child.trees[i]) {
      h.child_trees[i] = decode_uvd_kd(*model.child.trees[i]);
    }
  }
  h.child_rows = model.child.rows;
  return h;
}

UvdTileModel encode_uvd_header(const UvdHeader& h, const UvdTileModel& model) {
  const std::size_t n = model.slots.size();
  if (h.top_symbols.size() != n || h.lod.size() != n) {
    fail("model: header slot arrays differ from the slot count");
  }
  UvdTileModel out = model;
  for (std::size_t i = 0; i < n; ++i) {
    if (out.slots[i]) {
      out.slots[i]->leaf = h.top_symbols[i] == 3;
    }
  }
  const UvdSlotPaths paths = uvd_slot_paths(h.top_symbols);
  out.cell_starts.assign(4 * (n + 1), std::byte{0});
  std::uint32_t run = 0;
  for (std::size_t i = 0; i < n; ++i) {
    wr32(out.cell_starts, 4 * i, run);
    run += out.slots[i] ? static_cast<std::uint32_t>(out.slots[i]->cells.size() / 36) : 0u;
  }
  wr32(out.cell_starts, 4 * n, run);
  out.lod.assign(4 * n, std::byte{0});
  for (std::size_t i = 0; i < n; ++i) wrf(out.lod, 4 * i, out.slots[i] ? h.lod[i] : -1.0f);
  out.top_kd.nodes = encode_uvd_nodes(h.top_symbols);
  out.top_kd.splits.assign(4 * h.top_splits.size(), std::byte{0});
  for (std::size_t i = 0; i < h.top_splits.size(); ++i) wrf(out.top_kd.splits, 4 * i, h.top_splits[i]);
  out.banner = h.banner;
  out.lod_base = h.lod_base;
  out.reserved10 = h.reserved10;
  out.world_min = h.world_min;
  out.world_max = h.world_max;
  out.widths = h.widths;
  out.path_bits = paths.path_bits;
  out.slot_paths = paths.bytes;
  out.object_boxes = encode_floats<6>(h.objects.boxes);
  out.object_distances.reset();
  if (h.objects.distances) {
    out.object_distances = encode_floats<8>(*h.objects.distances);
  }
  out.object_ids.assign(4 * h.objects.ids.size(), std::byte{0});
  for (std::size_t i = 0; i < h.objects.ids.size(); ++i) wr32(out.object_ids, 4 * i, h.objects.ids[i]);
  out.run_list_a = encode_run(h.run_a, h.widths[0], h.widths[1]);
  out.run_list_b = encode_run(h.run_b, h.widths[2], h.widths[3]);
  out.cluster_nodes.assign(20 * h.clusters.size(), std::byte{0});
  for (std::size_t i = 0; i < h.clusters.size(); ++i) {
    const std::size_t o = 20 * i;
    const UvdCluster& c = h.clusters[i];
    wr32(out.cluster_nodes, o, c.portal_start);
    wr32(out.cluster_nodes, o + 4, c.portal_count);
    const std::array<std::uint16_t, 6> box{c.x[0], c.y[0], c.y[1], c.z[0], c.z[1], c.x[1]};
    for (std::size_t k = 0; k < 6; ++k) wr16(out.cluster_nodes, o + 8 + 2 * k, box[k]);
  }
  out.cluster_portals = h.cluster_portals;
  out.gates.count = h.gates.count;
  out.gates.records.assign(12 * h.gates.records.size(), std::byte{0});
  for (std::size_t i = 0; i < h.gates.records.size(); ++i) {
    for (std::size_t k = 0; k < 3; ++k) wr32(out.gates.records, 12 * i + 4 * k, h.gates.records[i][k]);
  }
  out.gates.lists = h.gates.lists;
  out.gates.trailer = h.gates.trailer;
  out.child.trees.assign(h.child_trees.size(), std::nullopt);
  for (std::size_t i = 0; i < h.child_trees.size(); ++i) {
    if (h.child_trees[i]) {
      out.child.trees[i] = encode_uvd_kd(*h.child_trees[i]);
    }
  }
  out.child.rows = h.child_rows;
  return out;
}

}  // namespace fo4::previs
