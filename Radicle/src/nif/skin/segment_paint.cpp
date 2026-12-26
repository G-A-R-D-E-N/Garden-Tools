#include "fo4/nif/skin/segment_paint.hpp"

#include "fo4/nif/nif_write.hpp"
#include "skin_weights.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <numeric>
#include <stdexcept>
#include <string>

namespace fo4::nif {
namespace {

constexpr std::int64_t k_none = -1;

struct Owner {
  std::int64_t segment{k_none};
  std::int64_t sub{k_none};

  bool operator==(const Owner&) const = default;
};

struct Group {
  Owner owner;
  std::size_t first{0};
};

void claim(std::vector<std::uint8_t>& claimed, std::uint32_t start, std::uint32_t count, std::size_t& first,
           std::size_t& end) {
  if (start % 3 != 0) throw std::invalid_argument("a segment does not start on a triangle");
  first = start / 3;
  end = first + count;
  if (end > claimed.size()) throw std::invalid_argument("a segment runs past the shape's triangles");
  for (std::size_t t = first; t < end; ++t) {
    if (claimed[t] != 0) throw std::invalid_argument("segment ranges overlap, so the shape cannot be painted");
    claimed[t] = 1;
  }
}

std::vector<Owner> owners_of(const SegmentTable& table, std::size_t triangles) {
  std::vector<Owner> owners(triangles);
  std::vector<std::uint8_t> in_segment(triangles, 0);
  std::vector<std::uint8_t> in_sub(triangles, 0);
  for (std::size_t s = 0; s < table.segments.size(); ++s) {
    const auto& segment = table.segments[s];
    std::size_t first = 0;
    std::size_t end = 0;
    claim(in_segment, segment.start_index, segment.primitives, first, end);
    for (std::size_t t = first; t < end; ++t) owners[t].segment = static_cast<std::int64_t>(s);
    for (std::size_t k = 0; k < segment.sub_segments.size(); ++k) {
      const auto& sub = segment.sub_segments[k];
      std::size_t sub_first = 0;
      std::size_t sub_end = 0;
      claim(in_sub, sub.start_index, sub.primitives, sub_first, sub_end);
      if (sub_first != sub_end && (sub_first < first || sub_end > end)) {
        throw std::invalid_argument("a sub-segment runs outside its segment");
      }
      for (std::size_t t = sub_first; t < sub_end; ++t) owners[t].sub = static_cast<std::int64_t>(k);
    }
  }
  return owners;
}

// Invariant: groups keep the order their ranges had in the file; triangles in no segment go last.
std::vector<Group> groups_of(const SegmentTable& table, std::span<const Owner> owners) {
  std::vector<std::size_t> segments(table.segments.size());
  std::iota(segments.begin(), segments.end(), std::size_t{0});
  std::stable_sort(segments.begin(), segments.end(), [&table](std::size_t a, std::size_t b) {
    return table.segments[a].start_index < table.segments[b].start_index;
  });
  std::vector<Group> groups;
  for (const auto s : segments) {
    const auto& segment = table.segments[s];
    const auto id = static_cast<std::int64_t>(s);
    std::vector<Group> inside;
    const Owner bare{id, k_none};
    const auto loose = std::find(owners.begin(), owners.end(), bare);
    const auto loose_at = loose != owners.end() ? static_cast<std::size_t>(loose - owners.begin())
                                                : std::size_t{segment.start_index} / 3 + segment.primitives;
    inside.push_back({bare, loose_at});
    for (std::size_t k = 0; k < segment.sub_segments.size(); ++k) {
      inside.push_back({{id, static_cast<std::int64_t>(k)}, segment.sub_segments[k].start_index / 3});
    }
    std::stable_sort(inside.begin(), inside.end(), [](const Group& a, const Group& b) { return a.first < b.first; });
    groups.insert(groups.end(), inside.begin(), inside.end());
  }
  groups.push_back({Owner{}, owners.size()});
  return groups;
}

}

std::vector<std::byte> paint_shape_segments(const NifFile& nif, std::uint32_t block, const SegmentPaint& paint,
                                            std::span<const Point> centers, SegmentPaintReport* report) {
  if (block >= nif.blocks().size() || nif.blocks()[block].type != "BSSubIndexTriShape") {
    throw std::invalid_argument("segments can be painted on a BSSubIndexTriShape only");
  }
  if (!(paint.radius > 0.0f) || !std::isfinite(paint.radius)) {
    throw std::invalid_argument("the brush radius must be positive and finite");
  }
  if (centers.empty()) throw std::invalid_argument("the brush stroke has no points");
  for (const auto& center : centers) {
    for (const float value : center) {
      if (!std::isfinite(value)) throw std::invalid_argument("the brush center must be finite");
    }
  }
  auto table = read_segments(nif, block);
  if (paint.segment >= table.segments.size()) throw std::invalid_argument("the shape has no such segment");
  const auto subs = table.segments[paint.segment].sub_segments.size();
  if (subs == 0 && paint.sub_segment) throw std::invalid_argument("that segment has no sub-segments");
  if (subs != 0 && !paint.sub_segment) throw std::invalid_argument("pick a sub-segment of that segment");
  if (paint.sub_segment && *paint.sub_segment >= subs) throw std::invalid_argument("the segment has no such sub-segment");
  const Owner target{static_cast<std::int64_t>(paint.segment),
                     paint.sub_segment ? static_cast<std::int64_t>(*paint.sub_segment) : k_none};

  const auto decoded = read_shape(nif, block);
  const auto layout = shape_detail::read_layout(nif, block);
  const auto triangles = decoded.tris.size() / 3;
  if (triangles == 0 || triangles != layout.triangle_count) {
    throw std::invalid_argument("the shape's triangles cannot be read");
  }
  const auto corner = [&decoded](std::size_t index) {
    const std::size_t v = decoded.tris[index];
    if (v * 3 + 2 >= decoded.verts.size()) throw std::invalid_argument("a triangle names a vertex past the mesh");
    return Point{decoded.verts[v * 3], decoded.verts[v * 3 + 1], decoded.verts[v * 3 + 2]};
  };
  const auto before = owners_of(table, triangles);
  auto after = before;
  SegmentPaintReport result;
  for (std::size_t t = 0; t < triangles; ++t) {
    const auto a = corner(t * 3);
    const auto b = corner(t * 3 + 1);
    const auto c = corner(t * 3 + 2);
    const bool hit = std::any_of(centers.begin(), centers.end(), [&](const Point& center) {
      return skin_detail::distance_to_triangle(center, a, b, c) < paint.radius;
    });
    if (!hit) continue;
    ++result.in_reach;
    if (before[t] == target) continue;
    after[t] = target;
    ++result.changed;
  }
  if (report != nullptr) *report = result;
  if (result.changed == 0) return nif.bytes();

  std::vector<std::size_t> order;
  order.reserve(triangles);
  for (auto& segment : table.segments) {
    segment.primitives = 0;
    for (auto& sub : segment.sub_segments) sub.primitives = 0;
  }
  std::int64_t open = k_none;
  for (const auto& group : groups_of(table, before)) {
    const auto start = static_cast<std::uint32_t>(order.size() * 3);
    for (std::size_t t = 0; t < triangles; ++t) {
      if (after[t] == group.owner) order.push_back(t);
    }
    if (group.owner.segment == k_none) continue;
    const auto count = static_cast<std::uint32_t>(order.size()) - start / 3;
    auto& segment = table.segments[static_cast<std::size_t>(group.owner.segment)];
    if (group.owner.segment != open) {
      segment.start_index = start;
      open = group.owner.segment;
    }
    segment.primitives += count;
    if (group.owner.sub == k_none) continue;
    auto& sub = segment.sub_segments[static_cast<std::size_t>(group.owner.sub)];
    sub.start_index = start;
    sub.primitives = count;
  }

  const std::array<Edit, 1> edits{Edit{block, "segments", table}};
  const auto rewritten = read_nif(apply_edits(nif, edits));
  auto model = write_detail::load_model(rewritten);
  auto& bytes = model.blocks[block];
  if (layout.triangles_at + triangles * 6 > bytes.size()) throw std::invalid_argument("the triangles run past the block");
  for (std::size_t i = 0; i < triangles; ++i) {
    for (std::size_t k = 0; k < 3; ++k) {
      write_detail::write_int(bytes, layout.triangles_at + i * 6 + k * 2, decoded.tris[order[i] * 3 + k]);
    }
  }
  return write_detail::serialize(model);
}

}
