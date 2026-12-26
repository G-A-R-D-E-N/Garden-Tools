#include "fo4/previs/uvd.hpp"
#include <algorithm>
#include <string>
#include "uvd_tile_internal.hpp"
#include <bit>
#include <cmath>
#include <unordered_set>
#include <limits>
#include "fo4/previs/precombine_plan.hpp"
#include "precombine_math.hpp"
#include "fo4/core/hash.hpp"
#include <map>
#include <set>

// --- inlined from uvd_tile_check_internal.hpp ---
namespace fo4::previs::detail {

void validate_uvd_bodies(const UvdTileModel& model, const UvdBodies& bodies, UvdTileClaims& claims);
void validate_uvd_header(const UvdTileModel& model, const UvdHeader& header, UvdTileClaims& claims);

}  // namespace fo4::previs::detail


namespace fo4::previs {

namespace {

constexpr std::array<UvdClaimInfo, k_uvd_claim_count> k_claims{{
    {"cell: portal starts chain", true},
    {"cell: portal counts sum to the portal region", true},
    {"cell: aabb pairs ordered (lo <= hi)", true},
    {"leaf tile: cluster count == distinct cell clusters", true},
    {"portal: face <= 5", true},
    {"portal: outside <=> all-ones target", true},
    {"portal: outside => cell 0 and no hierarchy", true},
    {"portal: target slot holds a tile", true},
    {"portal: target cell in range", true},
    {"portal: hierarchy <=> target tile is not a leaf", true},
    {"portal: cross-tile same-level plane on the face boundary", true},
    {"portal: same-level non-door rects ordered", true},
    {"kd: node symbols consume exactly n nodes", true},
    {"kd: node region re-encodes from symbols", true},
    {"kd: leaf entries have no stored cut", true},
    {"kd: stored cuts inside their region", true},
    {"kd: leaf map entries address a cell, a bsp root or solid", true},
    {"kd: map width == bitlen(max(cells-1, bsp-1)) + 1 (no bsp)", true},
    {"kd: every cell appears in the leaf map (no bsp)", true},
    {"plane: finite unit normal", true},
    {"bsp: plane index in range", true},
    {"bsp: children in range", true},
    {"bsp: every node reachable from a leaf-map root", true},
    {"top kd: node symbols consume exactly n nodes", true},
    {"top kd: leaf <=> FLT_MAX cut", true},
    {"top kd: tile box == node region (bit-exact)", true},
    {"top kd: tile leaf flag <=> kd leaf node", true},
    {"top kd: every kd leaf slot holds a tile", true},
    {"top kd: nodes re-encode from symbols", true},
    {"slot paths: re-derived from the tree == stored", true},
    {"cell starts: re-derived from the tiles == stored", true},
    {"lod: -1 iff empty slot", true},
    {"lod: finite and positive for tiles", true},
    {"header: lod base 512 == banner T", true},
    {"header: world box finite and ordered", true},
    {"header: reserved word is zero", true},
    {"objects: boxes finite and ordered", true},
    {"objects: ids distinct", true},
    {"objects: distance padding words (w == 0, last == FLT_MAX or 2^24)", true},
    {"clusters: portal starts chain", true},
    {"clusters: counts sum to the portal region", true},
    {"clusters: aabb ordered (lo <= hi)", true},
    {"gates: count > 0 iff records and trailer exist", true},
    {"child: tree node symbols consume exactly n nodes", true},
    {"child: tree node region re-encodes from symbols", true},
    {"child: leaf rows == leaf tiles", true},
    {"kd: map width == bitlen(max(cells-1, bsp-1)) + 1 (with bsp)", false},
    {"portal: cross-tile link has a reverse link (face ^ 1) in the target (measured)", false},
    {"objects: distance record xyz == box", false},
}};

}  // namespace

const UvdClaimInfo& uvd_claim_info(UvdClaim claim) { return k_claims[static_cast<std::size_t>(claim)]; }

std::vector<UvdTileViolation> UvdTileClaims::violations() const {
  std::vector<UvdTileViolation> out;
  if (layout_failures_ != 0) {
    out.push_back({"layout: a region cannot be decoded", layout_failures_, layout_failures_, layout_reasons_});
  }
  for (std::size_t i = 0; i < k_uvd_claim_count; ++i) {
    const Slot& slot = slots_[i];
    if (!k_claims[i].enforced || slot.count.pass == slot.count.total) {
      continue;
    }
    out.push_back({k_claims[i].name, slot.count.total - slot.count.pass, slot.count.total, slot.examples});
  }
  return out;
}

std::vector<std::string> UvdTileClaims::lines() const {
  std::vector<std::string> out;
  for (std::size_t i = 0; i < k_uvd_claim_count; ++i) {
    const UvdClaimCount& c = slots_[i].count;
    if (c.total == 0) {
      continue;
    }
    out.push_back(std::string(k_claims[i].enforced ? "invariant " : "measured  ") + k_claims[i].name + ": " + std::to_string(c.pass) + "/" + std::to_string(c.total));
  }
  return out;
}

UvdTileRoundTrip uvd_tile_round_trips(std::span<const std::byte> bytes, const UvdTileModel& model) {
  const auto same = [&bytes](const UvdBytes& written) { return std::equal(written.begin(), written.end(), bytes.begin(), bytes.end()); };
  UvdTileRoundTrip r;
  try {
    r.stage1 = same(write_uvd_tiles(model));
    const UvdBodies bodies = decode_uvd_bodies(model);
    const UvdHeader header = decode_uvd_header(model);
    const UvdTileModel rebuilt = encode_uvd_bodies(bodies, model);
    r.stage2 = same(write_uvd_tiles(rebuilt));
    r.stage3 = same(write_uvd_tiles(encode_uvd_header(header, rebuilt)));
  } catch (const UvdTileLayoutError&) {
    return r;
  }
  return r;
}

void validate_uvd_tiles(const UvdTileModel& model, UvdTileClaims& claims) {
  try {
    const UvdBodies bodies = decode_uvd_bodies(model);
    const UvdHeader header = decode_uvd_header(model);
    detail::validate_uvd_bodies(model, bodies, claims);
    detail::validate_uvd_header(model, header, claims);
  } catch (const UvdTileLayoutError& e) {
    claims.add_layout_error(e.reason());
  }
}

std::vector<UvdTileViolation> validate_uvd_tiles(const UvdTileModel& model) {
  UvdTileClaims claims;
  validate_uvd_tiles(model, claims);
  return claims.violations();
}

}  // namespace fo4::previs


// --- merged from uvd_tile_check_body.cpp ---
namespace fo4::previs::detail {

namespace {

using Slots = std::vector<std::optional<UvdTileBody>>;

std::uint32_t bit_length(std::uint32_t x) { return x == 0 ? 0u : 32u - static_cast<std::uint32_t>(std::countl_zero(x)); }

std::uint64_t map_all(std::uint32_t width) { return (std::uint64_t{1} << width) - 1; }
std::uint64_t map_high(std::uint32_t width) { return width == 0 ? 0 : std::uint64_t{1} << (width - 1); }

void validate_reciprocity(const Slots& slots, UvdTileClaims& claims) {
  const std::uint64_t n = slots.size();
  const auto key = [n](std::uint64_t slot, std::uint64_t face, std::uint64_t target) { return (slot * 6 + face) * n + target; };
  std::unordered_set<std::uint64_t> links;
  for (std::uint64_t slot = 0; slot < n; ++slot) {
    if (!slots[slot]) {
      continue;
    }
    for (const UvdPortal& p : slots[slot]->portals) {
      if (p.outside == 0 && p.target != slot) {
        links.insert(key(slot, p.face, p.target));
      }
    }
  }
  for (const std::uint64_t k : links) {
    const std::uint64_t target = k % n;
    const std::uint64_t slot = k / n / 6;
    const std::uint64_t face = (k / n) % 6;
    claims.check(UvdClaim::PortalReciprocity, links.contains(key(target, face ^ 1u, slot)),
                 [&] { return "slot " + std::to_string(slot) + " face " + std::to_string(face) + " target " + std::to_string(target); });
  }
}

void validate_tile(std::size_t slot, const UvdTileBody& d, UvdTileClaims& claims) {
  const auto where = [slot] { return "slot " + std::to_string(slot); };
  std::uint64_t run = 0;
  bool chain = true;
  bool ordered = true;
  for (const UvdCell& c : d.cells) {
    if (c.portal_start != run) {
      chain = false;
    }
    run += c.portal_count;
    for (const auto* axis : {&c.x, &c.y, &c.z}) {
      if (!((*axis)[0] <= (*axis)[1])) {
        ordered = false;
      }
    }
  }
  claims.check(UvdClaim::CellPortalChain, chain, where);
  claims.check(UvdClaim::CellPortalSum, run == d.portals.size(), where);
  claims.check(UvdClaim::CellAabbOrdered, ordered, where);
  if (d.leaf) {
    std::unordered_set<std::uint32_t> clusters;
    for (const UvdCell& c : d.cells) clusters.insert(c.cluster);
    claims.check(UvdClaim::LeafClusterCount, clusters.size() == d.cluster_count, where);
  }
}

void validate_portal(const UvdPortal& p, const Slots& slots, std::size_t slot, std::size_t index, UvdTileClaims& claims) {
  const auto where = [slot, index] { return "slot " + std::to_string(slot) + " portal " + std::to_string(index); };
  claims.check(UvdClaim::PortalFace, p.face <= 5, where);
  claims.check(UvdClaim::PortalOutsideTarget, (p.outside == 1) == (p.target == k_uvd_outside_target), where);
  if (p.outside != 0) {
    claims.check(UvdClaim::PortalOutsideCellHier, p.target_cell == 0 && p.hier == 0, where);
    return;
  }
  const bool has = p.target < slots.size() && slots[p.target].has_value();
  claims.check(UvdClaim::PortalTargetTile, has, where);
  if (!has) {
    return;
  }
  const UvdTileBody& target = *slots[p.target];
  claims.check(UvdClaim::PortalTargetCell, p.target_cell < target.cells.size(), where);
  claims.check(UvdClaim::PortalHierarchy, (p.hier == 1) == !target.leaf, where);
  if (p.hier == 0 && p.target != slot) {
    claims.check(UvdClaim::PortalPlaneBoundary, p.plane == ((p.face & 1u) != 0 ? 0xffffu : 0u), where);
  }
  if (p.hier == 0 && p.door == 0) {
    claims.check(UvdClaim::PortalRects, p.rect0[0] <= p.rect0[1] && p.rect1[0] <= p.rect1[1], where);
  }
}

void validate_kd(const UvdTileBytes& raw, const UvdTileBody& d, std::size_t slot, UvdTileClaims& claims) {
  const auto where = [slot] { return "slot " + std::to_string(slot); };
  const UvdKd& kd = *d.kd;
  const std::uint64_t n = kd.node_count;
  const std::array<double, 3> lo{d.box[0], d.box[1], d.box[2]};
  const std::array<double, 3> hi{d.box[3], d.box[4], d.box[5]};
  const UvdKdWalk walk = walk_uvd_kd(kd.symbols, kd.splits, lo, hi);
  const std::uint64_t leaves = static_cast<std::uint64_t>(std::count(kd.symbols.begin(), kd.symbols.end(), std::uint8_t{3}));
  claims.check(UvdClaim::KdConsume, walk.ok && leaves == (n + 1) / 2, where);
  claims.check(UvdClaim::KdReencode, encode_uvd_nodes(kd.symbols) == raw.kd->nodes, where);
  bool no_leaf_cut = true;
  for (std::size_t i = 0; i < kd.splits.size(); ++i) {
    if (i < kd.symbols.size() && kd.symbols[i] == 3 && !(kd.splits[i] == 0.0f)) {
      no_leaf_cut = false;
    }
  }
  claims.check(UvdClaim::KdLeafNoCut, no_leaf_cut, where);
  bool cuts_ok = true;
  for (std::size_t i = 0; i < walk.cuts.size(); ++i) {
    const auto& c = walk.cuts[i];
    if (c && c->stored && !(c->cut >= walk.regions[i].lo[c->axis] && c->cut <= walk.regions[i].hi[c->axis])) {
      cuts_ok = false;
    }
  }
  claims.check(UvdClaim::KdCutsInside, cuts_ok, where);
  const std::uint32_t w = kd.map_width;
  const std::uint64_t all = map_all(w);
  const std::uint64_t high = map_high(w);
  bool map_ok = true;
  for (const std::uint32_t v : kd.entries) {
    const bool good = v == all || (v >= high ? !d.bsp.empty() && v - high < d.bsp.size() : v < d.cells.size());
    if (!good) {
      map_ok = false;
    }
  }
  claims.check(UvdClaim::KdMapEntries, map_ok, where);
  if (d.bsp.empty()) {
    claims.check(UvdClaim::KdMapWidth, w == bit_length(static_cast<std::uint32_t>(d.cells.size() - 1)) + 1, where);
    std::vector<char> seen(d.cells.size(), 0);
    for (const std::uint32_t v : kd.entries) {
      if (v < seen.size()) {
        seen[v] = 1;
      }
    }
    claims.check(UvdClaim::KdEveryCell, std::count(seen.begin(), seen.end(), char{0}) == 0, where);
  } else {
    const std::int64_t top = std::max<std::int64_t>(static_cast<std::int64_t>(d.cells.size()) - 1, static_cast<std::int64_t>(d.bsp.size()) - 1);
    claims.check(UvdClaim::KdMapWidthBsp, w == bit_length(static_cast<std::uint32_t>(top)) + 1, where);
  }
}

void validate_bsp(const UvdTileBody& d, std::size_t slot, UvdTileClaims& claims) {
  const auto where = [slot] { return "slot " + std::to_string(slot); };
  bool plane_ok = true;
  for (const UvdPlane& p : d.planes) {
    const double len = std::hypot(static_cast<double>(p[0]), static_cast<double>(p[1]), static_cast<double>(p[2]));
    if (!std::all_of(p.begin(), p.end(), [](float v) { return std::isfinite(v); }) || std::abs(len - 1) > 1e-3) {
      plane_ok = false;
    }
  }
  claims.check(UvdClaim::PlaneUnit, plane_ok, where);
  if (d.bsp.empty()) {
    return;
  }
  const UvdKd& kd = *d.kd;
  claims.check(UvdClaim::BspPlaneRange, std::all_of(d.bsp.begin(), d.bsp.end(), [&](const UvdBspNode& b) { return b.plane < d.planes.size(); }), where);
  const auto child_ok = [&](const UvdBspNode& b) {
    return (b.low_is_cell != 0 ? b.low < d.cells.size() : b.low < d.bsp.size()) &&
           (b.high_is_cell != 0 ? b.high < d.cells.size() : b.high < d.bsp.size());
  };
  claims.check(UvdClaim::BspChildRange, std::all_of(d.bsp.begin(), d.bsp.end(), child_ok), where);
  const std::uint64_t all = map_all(kd.map_width);
  const std::uint64_t high = map_high(kd.map_width);
  std::unordered_set<std::uint64_t> reached;
  for (const std::uint32_t v : kd.entries) {
    if (v != all && v >= high) {
      reached.insert(v - high);
    }
  }
  std::vector<std::uint64_t> stack(reached.begin(), reached.end());
  while (!stack.empty()) {
    const std::uint64_t at = stack.back();
    stack.pop_back();
    if (at >= d.bsp.size()) {
      continue;
    }
    const UvdBspNode& b = d.bsp[at];
    const std::array<std::pair<std::uint32_t, std::uint32_t>, 2> kids{{{b.low_is_cell, b.low}, {b.high_is_cell, b.high}}};
    for (const auto& [is_cell, idx] : kids) {
      if (is_cell == 0 && reached.insert(idx).second) {
        stack.push_back(idx);
      }
    }
  }
  claims.check(UvdClaim::BspReachable, reached.size() == d.bsp.size(), where);
}

}  // namespace

void validate_uvd_bodies(const UvdTileModel& model, const UvdBodies& bodies, UvdTileClaims& claims) {
  validate_reciprocity(bodies.slots, claims);
  for (std::size_t slot = 0; slot < bodies.slots.size(); ++slot) {
    if (!bodies.slots[slot]) {
      continue;
    }
    const UvdTileBody& d = *bodies.slots[slot];
    validate_tile(slot, d, claims);
    for (std::size_t i = 0; i < d.portals.size(); ++i) validate_portal(d.portals[i], bodies.slots, slot, i, claims);
    if (d.leaf && d.kd && model.slots[slot] && model.slots[slot]->kd) {
      validate_kd(*model.slots[slot], d, slot, claims);
      validate_bsp(d, slot, claims);
    }
  }
}

}  // namespace fo4::previs::detail


// --- merged from uvd_tile_check_header.cpp ---
namespace fo4::previs::detail {

namespace {

constexpr float k_flt_max = std::numeric_limits<float>::max();
constexpr float k_two_pow_24 = 16777216.0f;

std::uint64_t leaf_count(std::span<const std::uint8_t> symbols) {
  return static_cast<std::uint64_t>(std::count(symbols.begin(), symbols.end(), std::uint8_t{3}));
}

bool slot_paths_match(const UvdTileModel& model, std::span<const std::uint8_t> symbols) {
  try {
    const UvdSlotPaths paths = uvd_slot_paths(symbols);
    return paths.path_bits == model.path_bits && paths.bytes == model.slot_paths;
  } catch (const UvdTileLayoutError&) {
    return false;
  }
}

bool cell_starts_match(const UvdTileModel& model) {
  const std::size_t n = model.slots.size();
  if (model.cell_starts.size() < 4 * (n + 1)) {
    return false;
  }
  std::uint64_t run = 0;
  bool ok = true;
  for (std::size_t i = 0; i < n; ++i) {
    if (rd32(model.cell_starts, 4 * i) != run) {
      ok = false;
    }
    run += model.slots[i] ? model.slots[i]->cells.size() / 36 : 0;
  }
  return ok && rd32(model.cell_starts, 4 * n) == run;
}

void validate_top_kd(const UvdTileModel& model, const UvdHeader& h, UvdTileClaims& claims) {
  const std::size_t n = model.slots.size();
  const auto& sym = h.top_symbols;
  const auto where = [] { return std::string{"header"}; };
  const std::array<double, 3> lo{h.world_min[0], h.world_min[1], h.world_min[2]};
  const std::array<double, 3> hi{h.world_max[0], h.world_max[1], h.world_max[2]};
  const UvdKdWalk walk = walk_uvd_kd(sym, h.top_splits, lo, hi, false);
  claims.check(UvdClaim::TopConsume, walk.ok && leaf_count(sym) == (n + 1) / 2, where);
  bool flt_max = h.top_splits.size() == n;
  for (std::size_t i = 0; i < sym.size(); ++i) {
    const bool is_max = i < h.top_splits.size() && h.top_splits[i] == k_flt_max;
    if ((sym[i] == 3) != is_max) {
      flt_max = false;
    }
  }
  claims.check(UvdClaim::TopLeafFltMax, flt_max, where);
  claims.check(UvdClaim::TopReencode, encode_uvd_nodes(sym) == model.top_kd.nodes, where);
  bool leaf_ok = true;
  for (std::size_t i = 0; i < n; ++i) {
    const auto& tile = model.slots[i];
    if (!tile) {
      if (sym[i] == 3) {
        leaf_ok = false;
      }
      continue;
    }
    const auto at = [i] { return "slot " + std::to_string(i); };
    bool same = i < walk.regions.size();
    for (std::size_t a = 0; same && a < 3; ++a) {
      same = static_cast<double>(tile->box[a]) == walk.regions[i].lo[a] && static_cast<double>(tile->box[3 + a]) == walk.regions[i].hi[a];
    }
    claims.check(UvdClaim::TopBox, same, at);
    claims.check(UvdClaim::TopLeafFlag, tile->leaf == (sym[i] == 3), at);
    claims.check(UvdClaim::LodPositive, std::isfinite(h.lod[i]) && h.lod[i] > 0, at);
  }
  claims.check(UvdClaim::TopLeafSlot, leaf_ok, where);
  bool lod_ok = true;
  for (std::size_t i = 0; i < n; ++i) {
    if ((h.lod[i] == -1.0f) != !model.slots[i].has_value()) {
      lod_ok = false;
    }
  }
  claims.check(UvdClaim::LodEmpty, lod_ok, where);
  claims.check(UvdClaim::SlotPaths, slot_paths_match(model, sym), where);
  claims.check(UvdClaim::CellStarts, cell_starts_match(model), where);
}

void validate_objects(const UvdHeader& h, UvdTileClaims& claims) {
  const auto where = [] { return std::string{"header"}; };
  claims.check(UvdClaim::HeaderLodBase, h.lod_base == 512.0f && h.banner.starts_with("T 512.0 "), where);
  bool world_ok = true;
  for (std::size_t a = 0; a < 3; ++a) {
    if (!(std::isfinite(h.world_min[a]) && std::isfinite(h.world_max[a]) && h.world_min[a] <= h.world_max[a])) {
      world_ok = false;
    }
  }
  claims.check(UvdClaim::HeaderWorld, world_ok, where);
  claims.check(UvdClaim::HeaderReserved, h.reserved10 == 0, where);
  bool boxes_ok = true;
  for (const auto& b : h.objects.boxes) {
    if (!std::all_of(b.begin(), b.end(), [](float v) { return std::isfinite(v); })) {
      boxes_ok = false;
    }
    for (std::size_t a = 0; a < 3; ++a) {
      if (!(b[a] <= b[3 + a])) {
        boxes_ok = false;
      }
    }
  }
  claims.check(UvdClaim::ObjectBoxes, boxes_ok, where);
  const std::unordered_set<std::uint32_t> ids(h.objects.ids.begin(), h.objects.ids.end());
  claims.check(UvdClaim::ObjectIds, ids.size() == h.objects.ids.size(), where);
  if (!h.objects.distances) {
    return;
  }
  for (std::size_t i = 0; i < h.objects.distances->size(); ++i) {
    const auto& d = (*h.objects.distances)[i];
    const auto at = [i] { return "object " + std::to_string(i); };
    bool xyz = i < h.objects.boxes.size();
    for (std::size_t a = 0; xyz && a < 3; ++a) xyz = d[a] == h.objects.boxes[i][a] && d[4 + a] == h.objects.boxes[i][3 + a];
    claims.check(UvdClaim::ObjectDistanceBox, xyz, at);
    claims.check(UvdClaim::ObjectPadding, d[3] == 0.0f && (d[7] == k_flt_max || d[7] == k_two_pow_24), at);
  }
}

void validate_clusters_gates_child(const UvdTileModel& model, const UvdHeader& h, UvdTileClaims& claims) {
  const auto where = [] { return std::string{"header"}; };
  std::uint64_t cursor = 0;
  bool chain = true;
  bool ordered = true;
  for (const UvdCluster& c : h.clusters) {
    if (c.portal_start != cursor) {
      chain = false;
    }
    cursor += c.portal_count;
    if (!(c.x[0] <= c.x[1] && c.y[0] <= c.y[1] && c.z[0] <= c.z[1])) {
      ordered = false;
    }
  }
  claims.check(UvdClaim::ClusterChain, chain, where);
  claims.check(UvdClaim::ClusterSum, cursor * 16 == h.cluster_portals.size(), where);
  claims.check(UvdClaim::ClusterAabb, ordered, where);
  claims.check(UvdClaim::GatesPresence, (h.gates.count > 0) == (!h.gates.records.empty() && !h.gates.trailer.empty()), where);
  for (std::size_t i = 0; i < h.child_trees.size(); ++i) {
    if (!h.child_trees[i]) {
      continue;
    }
    const UvdKd& t = *h.child_trees[i];
    const auto at = [i] { return "tree " + std::to_string(i); };
    const UvdKdWalk walk = walk_uvd_kd(t.symbols, {}, {0, 0, 0}, {1, 1, 1});
    claims.check(UvdClaim::ChildConsume, walk.ok && leaf_count(t.symbols) == (static_cast<std::uint64_t>(t.node_count) + 1) / 2, at);
    claims.check(UvdClaim::ChildReencode, model.child.trees[i] && encode_uvd_nodes(t.symbols) == model.child.trees[i]->nodes, at);
  }
  const std::size_t leaves = static_cast<std::size_t>(std::count_if(model.slots.begin(), model.slots.end(), [](const auto& t) { return t && t->leaf; }));
  claims.check(UvdClaim::ChildRows, h.child_rows.size() == leaves, where);
}

}  // namespace

void validate_uvd_header(const UvdTileModel& model, const UvdHeader& header, UvdTileClaims& claims) {
  validate_top_kd(model, header, claims);
  validate_objects(header, claims);
  validate_clusters_gates_child(model, header, claims);
}

}  // namespace fo4::previs::detail

namespace fo4::previs {
namespace {

constexpr std::uint16_t k_resolves_here = 1;
constexpr std::int64_t k_hash_low_bits = 511;
constexpr std::uint32_t k_hash_class_shift = 2;
constexpr std::uint32_t k_non_occluder_bit = 0x80000000u;

using RoomIndex = std::map<std::uint32_t, const InteriorRoom*>;

RoomIndex index_rooms(const InteriorLayout& layout) {
  RoomIndex index;
  for (const auto& room : layout.rooms) index[room.id] = &room;
  return index;
}

bool resolves_here(const RoomIndex& rooms, std::uint32_t id) { return (rooms.at(id)->flags & k_resolves_here) != 0; }

std::uint32_t first_room(const RoomIndex& rooms, std::span<const std::uint32_t> contained) {
  std::uint32_t flagged = 0;
  bool any_flagged = false;
  for (const auto id : contained) {
    if (!resolves_here(rooms, id) || (any_flagged && id >= flagged)) continue;
    flagged = id;
    any_flagged = true;
  }
  return any_flagged ? flagged : *std::ranges::min_element(contained);
}

std::uint32_t resolve_room(const RoomIndex& rooms, std::span<const std::uint32_t> contained) {
  const auto room = first_room(rooms, contained);
  if (resolves_here(rooms, room)) return room;
  std::set<std::uint32_t> seen{room};
  std::vector<std::uint32_t> front{room};
  while (!front.empty()) {
    std::vector<std::uint32_t> found;
    for (const auto node : front) {
      for (const auto link : rooms.at(node)->links) {
        if (!rooms.contains(link) || !seen.insert(link).second) continue;
        found.push_back(link);
      }
    }
    for (const auto link : found) {
      if (resolves_here(rooms, link)) return link;
    }
    front = std::move(found);
  }
  return room;
}

bool portal_serves_room(const InteriorPortal& portal,
                        std::span<const std::uint32_t> contained,
                        std::uint32_t resolved,
                        const RoomIndex& rooms) {
  for (const auto id : portal.rooms) {
    if (std::ranges::find(contained, id) != contained.end()) return true;
  }
  for (const auto id : portal.rooms) {
    if (!rooms.contains(id)) continue;
    const std::array<std::uint32_t, 1> single{id};
    if (resolve_room(rooms, single) == resolved) return true;
  }
  return false;
}

std::uint32_t resolved_local(const env::Environment& env, const env::RecordRef& ref, std::uint32_t raw) {
  return env.resolve_link(ref, RawFormId{raw}).local().value();
}

}  // namespace

InteriorLayout load_interior_layout(const env::Environment& env, const FormKey& cell) {
  InteriorLayout out;
  const auto sig_xlrm = Signature::from_string("XLRM");
  for (const auto& child : env.cell_children(cell)) {
    const auto& ref = *child.ref;
    if (ref.record == nullptr || ref.record->header.signature != sig_refr) continue;
    const auto& record = *ref.record;
    const auto* data = find_subrecord(record, sig_data);
    if (find_subrecord(record, sig_name) == nullptr || data == nullptr || data->data.size() < 24) continue;
    forms::PositionRotation transform;
    transform.x = detail::read_f32_le(data->data, 0);
    transform.y = detail::read_f32_le(data->data, 4);
    transform.z = detail::read_f32_le(data->data, 8);
    transform.rx = detail::read_f32_le(data->data, 12);
    transform.ry = detail::read_f32_le(data->data, 16);
    transform.rz = detail::read_f32_le(data->data, 20);
    const auto id = record.form_key.local().value();
    out.refs.insert(id);
    const auto* xmbo = find_subrecord(record, Signature::from_string("XMBO"));
    if (xmbo != nullptr && xmbo->data.size() >= 12) {
      InteriorRoom room;
      room.id = id;
      room.transform = transform;
      for (std::size_t a = 0; a < 3; ++a) room.extent[a] = detail::read_f32_le(xmbo->data, 4 * a);
      const auto* xrmr = find_subrecord(record, Signature::from_string("XRMR"));
      if (xrmr != nullptr && xrmr->data.size() >= 4) {
        room.flags = static_cast<std::uint16_t>(std::to_integer<unsigned>(xrmr->data[2]) |
                                                (std::to_integer<unsigned>(xrmr->data[3]) << 8));
      }
      for (const auto& sub : record.subrecords) {
        if (sub.signature == sig_xlrm && sub.data.size() >= 4) {
          room.links.push_back(resolved_local(env, ref, detail::read_u32_le(sub.data, 0)));
        }
      }
      out.rooms.push_back(std::move(room));
      continue;
    }
    const auto* xpod = find_subrecord(record, Signature::from_string("XPOD"));
    const auto* xprm = find_subrecord(record, Signature::from_string("XPRM"));
    if (xmbo == nullptr && xpod != nullptr && xprm != nullptr && xpod->data.size() >= 8 && xprm->data.size() >= 12) {
      InteriorPortal portal;
      portal.id = id;
      portal.transform = transform;
      portal.half_width = detail::read_f32_le(xprm->data, 0);
      portal.half_height = detail::read_f32_le(xprm->data, 8);
      portal.rooms = {resolved_local(env, ref, detail::read_u32_le(xpod->data, 0)),
                      resolved_local(env, ref, detail::read_u32_le(xpod->data, 4))};
      out.portals.push_back(portal);
    }
  }
  return out;
}

bool interior_room_contains(const InteriorRoom& room, const std::array<double, 3>& point) {
  const auto rotation = detail::euler_matrix(room.transform.rx, room.transform.ry, room.transform.rz);
  const std::array<double, 3> delta{point[0] - room.transform.x, point[1] - room.transform.y, point[2] - room.transform.z};
  for (std::size_t b = 0; b < 3; ++b) {
    double along = 0.0;
    for (std::size_t a = 0; a < 3; ++a) along += rotation[a][b] * delta[a];
    if (std::abs(along) > room.extent[b]) return false;
  }
  return true;
}

bool interior_portal_hit(const InteriorPortal& portal, const std::array<double, 3>& centre, double radius) {
  const auto rotation = detail::euler_matrix(portal.transform.rx, portal.transform.ry, portal.transform.rz);
  const std::array<double, 3> delta{centre[0] - portal.transform.x, centre[1] - portal.transform.y,
                                    centre[2] - portal.transform.z};
  std::array<double, 3> axis{};
  for (std::size_t b = 0; b < 3; ++b) {
    double along = 0.0;
    for (std::size_t a = 0; a < 3; ++a) along += rotation[a][b] * delta[a];
    axis[b] = std::abs(along);
  }
  const double along = axis[0];
  const double thick = axis[1];
  const double up = axis[2];
  if (along - radius > portal.half_width || up - radius > portal.half_height || thick - radius > 0.0) return false;
  if (radius == 0.0) return false;
  const double reach = radius * std::cos((radius - thick) / radius);
  return along - reach <= portal.half_width && thick - reach <= portal.half_height;
}

std::uint32_t interior_first_room(const InteriorLayout& layout, std::span<const std::uint32_t> contained) {
  return first_room(index_rooms(layout), contained);
}

std::uint32_t interior_resolve_room(const InteriorLayout& layout, std::span<const std::uint32_t> contained) {
  return resolve_room(index_rooms(layout), contained);
}

std::vector<std::uint32_t> interior_rooms_containing(const InteriorLayout& layout, const std::array<double, 3>& point) {
  std::vector<std::uint32_t> out;
  for (const auto& room : layout.rooms) {
    if (interior_room_contains(room, point)) out.push_back(room.id);
  }
  return out;
}

std::uint32_t interior_hash_id(const std::array<double, 3>& centre, bool occludes) {
  std::array<std::byte, 12> bytes{};
  for (std::size_t a = 0; a < 3; ++a) {
    const auto floored = static_cast<std::int64_t>(std::floor(centre[a]));
    const auto wrapped = static_cast<std::uint32_t>(floored & ~k_hash_low_bits);
    const auto bits = std::bit_cast<std::uint32_t>(static_cast<float>(wrapped));
    for (std::size_t i = 0; i < 4; ++i) bytes[4 * a + i] = static_cast<std::byte>((bits >> (8 * i)) & 0xFFu);
  }
  return (fo4::crc32_raw(bytes) >> k_hash_class_shift) | (occludes ? 0u : k_non_occluder_bit);
}

std::uint32_t interior_named_room(const env::Environment& env, const env::RecordRef& reference) {
  const auto* xmbr = reference.record == nullptr ? nullptr : find_subrecord(*reference.record, Signature::from_string("XMBR"));
  if (xmbr == nullptr || xmbr->data.size() < 4) return 0;
  return resolved_local(env, reference, detail::read_u32_le(xmbr->data, 0));
}

InteriorKey interior_key(const InteriorLayout& layout, const ExteriorBoundSphere& bound, bool occludes,
                         std::uint32_t named_room) {
  const auto rooms = index_rooms(layout);
  std::vector<std::uint32_t> contained;
  if (rooms.contains(named_room)) {
    contained.push_back(named_room);
  } else {
    for (const auto& room : layout.rooms) {
      if (interior_room_contains(room, bound.centre)) contained.push_back(room.id);
    }
  }
  std::optional<std::uint32_t> resolved;
  bool linked = false;
  if (!contained.empty()) {
    resolved = resolve_room(rooms, contained);
    linked = *resolved != first_room(rooms, contained);
  }
  std::vector<std::uint32_t> hits;
  for (const auto& portal : layout.portals) {
    if (!interior_portal_hit(portal, bound.centre, bound.radius)) continue;
    const bool cell_level = !resolved && std::ranges::any_of(portal.rooms, [&](std::uint32_t id) { return !layout.refs.contains(id); });
    if (cell_level || (linked && portal_serves_room(portal, contained, *resolved, rooms))) hits.push_back(portal.id);
  }
  if (hits.size() == 1) return {InteriorKeyKind::portal, hits.front()};
  if (resolved) return {InteriorKeyKind::room, *resolved};
  return {InteriorKeyKind::spatial_hash, interior_hash_id(bound.centre, occludes)};
}

}  // namespace fo4::previs
