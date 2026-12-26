#include "fo4/previs/uvd.hpp"
#include "uvd_tile_internal.hpp"
#include <algorithm>
#include <limits>
#include <span>
#include <string>
#include "fo4/core/error.hpp"
#include <cmath>
#include <cstring>
#include <array>
#include "fo4/previs/detect.hpp"

namespace fo4::previs {

using namespace detail;

namespace {

constexpr std::uint64_t k_max_tile_bytes = std::uint64_t{1} << 24;

class Sink {
public:
  explicit Sink(std::size_t reserved) : out(reserved, std::byte{0}), pos(reserved) {}

  UvdBytes out;
  std::uint64_t pos;

  void place(std::uint64_t at, std::span<const std::byte> bytes) {
    if (out.size() < at + bytes.size()) {
      out.resize(at + bytes.size(), std::byte{0});
    }
    std::copy(bytes.begin(), bytes.end(), out.begin() + static_cast<std::ptrdiff_t>(at));
  }

  std::uint32_t put(std::span<const std::byte> bytes, bool whole = false) {
    if (bytes.empty()) {
      return 0;
    }
    const std::uint64_t at = pos;
    place(at, bytes);
    pos = whole ? at + bytes.size() : align16(at + bytes.size());
    return static_cast<std::uint32_t>(at);
  }

  void w32(std::uint64_t at, std::uint32_t v) { wr32(out, at, v); }
};

void require_records(const UvdBytes& bytes, std::size_t unit, const char* label) {
  if (bytes.size() % unit != 0) {
    fail(std::string("model: ") + label + " is not a whole number of " + std::to_string(unit) + "-byte records");
  }
}

void require_size(const char* label, std::uint64_t got, std::uint64_t want) {
  if (got != want) {
    fail(std::string("model: ") + label + " is " + std::to_string(got) + ", expected " + std::to_string(want));
  }
}

struct KdOffsets {
  std::uint32_t word{0};
  std::uint32_t node_off{0};
  std::uint32_t leaf_off{0};
  std::uint32_t split_count{0};
  std::uint32_t split_off{0};
};

KdOffsets write_kd(Sink& s, const UvdKdBytes& kd) {
  if (kd.map_width > 31) {
    fail("model: kd map width exceeds 31 bits");
  }
  if (kd.node_count >= (1u << 27)) {
    fail("model: kd node count exceeds 27 bits");
  }
  require_records(kd.splits, 4, "kd splits");
  KdOffsets o;
  o.node_off = s.put(kd.nodes);
  o.split_off = s.put(kd.splits);
  o.leaf_off = s.put(kd.leaf_map);
  o.split_count = static_cast<std::uint32_t>(kd.splits.size() / 4);
  o.word = (kd.node_count << 5u) | kd.map_width;
  return o;
}

UvdBytes write_tile(const UvdTileBytes& tile) {
  if (tile.leaf != tile.kd.has_value()) {
    fail(tile.leaf ? "model: leaf tile without a kd tree" : "model: interior tile carries a kd tree");
  }
  if (tile.flags > 127) {
    fail("model: tile flags exceed 7 bits");
  }
  require_records(tile.cells, 36, "tile cells");
  require_records(tile.planes, 16, "tile planes");
  require_records(tile.bsp, 8, "tile bsp");
  if (tile.cells.size() / 36 > 0xffff) {
    fail("model: more than 65535 cells in a tile");
  }
  if (tile.cluster_count > 0xffff) {
    fail("model: cluster count exceeds 16 bits");
  }
  Sink s(k_uvd_tile_header_bytes);
  for (std::size_t k = 0; k < 6; ++k) wrf(s.out, 4 * k, tile.box[k]);
  s.pos = k_uvd_tile_header_bytes;
  s.put(tile.cells);
  s.pos = align16(k_uvd_tile_header_bytes + tile.cells.size());
  s.w32(0x38, static_cast<std::uint32_t>(k_uvd_tile_header_bytes));
  s.w32(0x3c, s.put(tile.portals, true));
  s.w32(0x48, s.put(tile.planes));
  s.w32(0x4c, static_cast<std::uint32_t>(tile.planes.size() / 16));
  if (tile.kd) {
    const KdOffsets kd = write_kd(s, *tile.kd);
    s.w32(0x18, kd.word);
    s.w32(0x1c, kd.node_off);
    s.w32(0x20, kd.leaf_off);
    s.w32(0x24, kd.split_count);
    s.w32(0x28, kd.split_off);
  }
  s.w32(0x40, s.put(tile.bsp));
  s.w32(0x44, static_cast<std::uint32_t>(tile.bsp.size() / 8));
  if (s.pos >= k_max_tile_bytes) {
    fail("model: a tile reaches 16 MiB");
  }
  s.w32(0x2c, static_cast<std::uint32_t>((s.pos << 8u) | (static_cast<std::uint64_t>(tile.flags) << 1u) | (tile.leaf ? 1u : 0u)));
  wrf(s.out, 0x30, tile.expand);
  wr16(s.out, 0x34, static_cast<std::uint16_t>(tile.cells.size() / 36));
  wr16(s.out, 0x36, static_cast<std::uint16_t>(tile.cluster_count));
  s.out.resize(s.pos, std::byte{0});
  return std::move(s.out);
}

}  // namespace

UvdBytes write_uvd_tiles(const UvdTileModel& model) {
  const std::size_t n = model.slots.size();
  if (n == 0) {
    fail("model: no tile slots");
  }
  if (n >= (std::size_t{1} << 27)) {
    fail("model: slot count exceeds 27 bits");
  }
  if (model.banner.size() + k_uvd_banner_offset >= k_uvd_tome_header_bytes) {
    fail("model: banner does not fit inside the header");
  }
  if (model.banner.find('\0') != std::string::npos) {
    fail("model: banner contains a NUL");
  }
  Sink s(k_uvd_tome_header_bytes);
  const auto put = [&s](const UvdBytes& bytes, std::uint32_t hdr, bool whole = false) { s.w32(hdr, s.put(bytes, whole)); };
  wr32(s.out, 0, k_uvd_magic);
  wrf(s.out, 0x0c, model.lod_base);
  s.w32(0x10, model.reserved10);
  for (std::size_t a = 0; a < 3; ++a) {
    wrf(s.out, 0x14 + 4 * a, model.world_min[a]);
    wrf(s.out, 0x20 + 4 * a, model.world_max[a]);
  }
  std::copy_n(reinterpret_cast<const std::byte*>(model.banner.data()), model.banner.size(), s.out.begin() + static_cast<std::ptrdiff_t>(k_uvd_banner_offset));
  s.w32(0x2c, static_cast<std::uint32_t>(n << 5u));
  s.w32(0x90, static_cast<std::uint32_t>(n));
  s.w32(0x94, model.path_bits);
  require_records(model.top_kd.splits, 4, "top kd splits");
  put(model.top_kd.nodes, 0x30);
  s.w32(0x38, static_cast<std::uint32_t>(model.top_kd.splits.size() / 4));
  put(model.top_kd.splits, 0x3c);
  require_size("slotPaths bytes", model.slot_paths.size(), uvd_slot_path_bytes(n, model.path_bits));
  put(model.slot_paths, 0x98);
  require_size("lod bytes", model.lod.size(), 4 * n);
  put(model.lod, 0x9c);
  require_size("cellStarts bytes", model.cell_starts.size(), 4 * (n + 1));
  put(model.cell_starts, 0x88);
  std::uint32_t width_word = 0;
  for (std::size_t k = 0; k < 4; ++k) {
    if (model.widths[k] > 31) {
      fail("model: list width exceeds 5 bits");
    }
    width_word |= model.widths[k] << (5 * k);
  }
  s.w32(0x54, width_word);
  require_size("runListA bytes", model.run_list_a.bytes.size(), uvd_run_list_bytes(model.run_list_a.count, model.widths[0] + model.widths[1]));
  s.w32(0x5c, model.run_list_a.count);
  put(model.run_list_a.bytes, 0x58);
  require_size("runListB bytes", model.run_list_b.bytes.size(), uvd_run_list_bytes(model.run_list_b.count, model.widths[2] + model.widths[3]));
  s.w32(0x64, model.run_list_b.count);
  put(model.run_list_b.bytes, 0x60);
  require_records(model.cluster_nodes, 20, "cluster nodes");
  s.w32(0x7c, static_cast<std::uint32_t>(model.cluster_nodes.size() / 20));
  put(model.cluster_nodes, 0x80);
  put(model.cluster_portals, 0x84, true);
  require_records(model.gates.records, 12, "gate records");
  s.w32(0x68, model.gates.count);
  s.w32(0x74, static_cast<std::uint32_t>(model.gates.records.size() / 12));
  put(model.gates.records, 0x70);
  put(model.gates.lists, 0x78, true);
  require_records(model.object_boxes, 24, "object boxes");
  const std::size_t objects = model.object_boxes.size() / 24;
  s.w32(0x40, static_cast<std::uint32_t>(objects));
  put(model.object_boxes, 0x44);
  if (model.object_distances) {
    require_size("objectDistances bytes", model.object_distances->size(), 32 * objects);
  }
  put(model.object_distances ? *model.object_distances : UvdBytes{}, 0x48);
  require_size("objectIds bytes", model.object_ids.size(), 4 * objects);
  put(model.object_ids, 0x50);

  const std::uint64_t table_at = s.pos;
  s.w32(0xa0, static_cast<std::uint32_t>(table_at));
  s.pos = align16(table_at + 4 * n);
  UvdBytes table(4 * n, std::byte{0});
  std::uint32_t leaf_tiles = 0;
  for (std::size_t slot = 0; slot < n; ++slot) {
    if (!model.slots[slot]) {
      continue;
    }
    const UvdBytes tile = write_tile(*model.slots[slot]);
    wr32(table, 4 * slot, static_cast<std::uint32_t>(s.pos));
    s.place(s.pos, tile);
    s.pos += tile.size();
    if (model.slots[slot]->leaf) {
      ++leaf_tiles;
    }
  }
  s.place(table_at, table);
  s.w32(0x8c, leaf_tiles);
  s.w32(0x6c, model.gates.trailer.empty() ? 0u : static_cast<std::uint32_t>(s.pos));
  s.put(model.gates.trailer, true);
  s.pos = align16(s.pos);

  require_size("leaf match rows", model.child.rows.size(), leaf_tiles);
  const std::uint64_t rows_at = s.pos;
  s.w32(0xa4, static_cast<std::uint32_t>(rows_at));
  const std::uint64_t child_at = align16(rows_at + 16ull * leaf_tiles);
  s.w32(0xa8, static_cast<std::uint32_t>(child_at));
  const std::size_t count = model.child.trees.size();
  s.w32(0xac, static_cast<std::uint32_t>(count));
  UvdBytes desc(20 * count, std::byte{0});
  s.pos = align16(child_at + 20ull * count);
  std::size_t next_tree = 0;
  const auto emit_tree = [&](std::size_t i) {
    const auto& t = model.child.trees[i];
    if (!t) {
      return;
    }
    const KdOffsets kd = write_kd(s, *t);
    const std::array<std::uint32_t, 5> words{kd.word, kd.node_off, kd.leaf_off, kd.split_count, kd.split_off};
    for (std::size_t k = 0; k < 5; ++k) wr32(desc, 20 * i + 4 * k, words[k]);
  };
  UvdBytes row_buf(16ull * leaf_tiles, std::byte{0});
  for (std::size_t k = 0; k < model.child.rows.size(); ++k) {
    const UvdLeafRowBytes& row = model.child.rows[k];
    if (!row.block.empty()) {
      while (next_tree < row.trees_before && next_tree < count) emit_tree(next_tree++);
      wr32(row_buf, 16 * k + 4, s.put(row.block, true));
    }
    wr32(row_buf, 16 * k, row.words[0]);
    wr32(row_buf, 16 * k + 8, row.words[1]);
    wr32(row_buf, 16 * k + 12, row.words[2]);
  }
  while (next_tree < count) emit_tree(next_tree++);
  s.place(rows_at, row_buf);
  s.place(child_at, desc);
  const std::uint64_t size = align16(s.pos);
  if (size > std::numeric_limits<std::uint32_t>::max()) {
    fail("model: tome exceeds 4 GiB");
  }
  s.out.resize(size, std::byte{0});
  s.w32(8, static_cast<std::uint32_t>(size));
  s.w32(4, crc32c(std::span<const std::byte>(s.out).subspan(8)));
  return std::move(s.out);
}

}  // namespace fo4::previs

namespace fo4::previs {
namespace {

// Constraint: 0x50 is both the page header size and the word retail stores at page + 0x38 on all 9,313 pages.
constexpr std::size_t k_page_header = 0x50;
constexpr std::size_t k_leaf_row = 20;
constexpr std::size_t k_child_record = 16;
// Constraint: retail leaf rows open with 33, so the row tag is fixed and never a page header word.
constexpr std::uint32_t k_leaf_tag = 33;

void put_u32(std::vector<std::byte>& out, std::size_t at, std::uint32_t value) {
  std::memcpy(out.data() + at, &value, 4);
}

void put_f32(std::vector<std::byte>& out, std::size_t at, float value) {
  std::memcpy(out.data() + at, &value, 4);
}

void put_u16(std::vector<std::byte>& out, std::size_t at, std::uint16_t value) {
  std::memcpy(out.data() + at, &value, 2);
}

std::uint16_t quantise(float value, float min, float max) {
  const float extent = max - min;
  if (!(extent > 0.0f)) return 0;
  const float normalised = ((value - min) / extent) * 2.0f - 1.0f;
  const float scaled = normalised * static_cast<float>(k_uvd_quantisation);
  const auto clamped = std::clamp(scaled, -static_cast<float>(k_uvd_quantisation),
                                  static_cast<float>(k_uvd_quantisation));
  return static_cast<std::uint16_t>(static_cast<std::int16_t>(std::lround(clamped)));
}

std::size_t page_payload_size(const UvdPage& page) {
  return align16(k_page_header + page.positions.size() / 3 * 6 + page.indices.size() * 2 + 2);
}

// Constraint: the writer and the patcher emit a page through one function, so a patched page is the same record a written one is and no second copy of the header layout can drift.
std::vector<std::byte> encode_page_payload(const UvdPage& page) {
  if (page.positions.size() % 3 != 0) throw parse_error(0, "a page needs xyz triples");
  for (const auto index : page.indices) {
    if (index >= page.positions.size() / 3) throw parse_error(0, "a page index exceeds its vertex count");
  }
  std::vector<std::byte> out(page_payload_size(page), std::byte{0});
  for (int axis = 0; axis < 3; ++axis) {
    put_f32(out, static_cast<std::size_t>(axis) * 4, page.min[axis]);
    put_f32(out, 0x0C + static_cast<std::size_t>(axis) * 4, page.max[axis]);
  }
  const float extent = std::max({page.max[0] - page.min[0], page.max[1] - page.min[1],
                                 page.max[2] - page.min[2], 1.0f});
  const auto vertex_count = static_cast<std::uint32_t>(page.positions.size() / 3);
  // Constraint: the measured page length is the payload size in Q8 at +0x2C, and bit0 marks a page with geometry.
  put_u32(out, 0x2C, (static_cast<std::uint32_t>(out.size()) << 8u) | (vertex_count > 0 ? 1u : 0u));
  put_f32(out, 0x30, std::max(1.0f, std::round(extent / 64.0f)));
  put_u32(out, 0x34, vertex_count);
  put_u32(out, 0x38, static_cast<std::uint32_t>(k_page_header));
  put_u32(out, 0x3C, static_cast<std::uint32_t>(page.indices.size()));
  std::size_t vertex_at = k_page_header;
  for (std::uint32_t vertex = 0; vertex < vertex_count; ++vertex) {
    const float* position = page.positions.data() + static_cast<std::size_t>(vertex) * 3;
    for (int axis = 0; axis < 3; ++axis) {
      put_u16(out, vertex_at + static_cast<std::size_t>(axis) * 2, quantise(position[axis], page.min[axis], page.max[axis]));
    }
    vertex_at += 6;
  }
  for (const auto index : page.indices) {
    put_u16(out, vertex_at, index);
    vertex_at += 2;
  }
  put_u16(out, vertex_at, k_uvd_index_end);
  return out;
}

std::uint32_t get_u32(std::span<const std::byte> bytes, std::size_t at) {
  std::uint32_t value = 0;
  std::memcpy(&value, bytes.data() + at, 4);
  return value;
}

float get_f32(std::span<const std::byte> bytes, std::size_t at) {
  float value = 0.0f;
  std::memcpy(&value, bytes.data() + at, 4);
  return value;
}

}  // namespace

std::vector<std::byte> write_uvd_tome(const UvdTomeRequest& request) {
  const std::size_t page_count = request.pages.size();
  std::size_t leaf_total = 0;
  for (const auto& page : request.pages) leaf_total += page.leaves.size();

  const std::size_t descriptor_start = k_uvd_first_section;
  const std::size_t section_start = descriptor_start + std::max<std::size_t>(page_count, 1) * k_uvd_page_record;
  const std::size_t page_entry_start = section_start;
  // Constraint: retail publishes page offsets as a u32 array, so each table slot is four bytes.
  std::size_t cursor = align16(page_entry_start + page_count * 4);
  std::vector<std::size_t> payload_at;
  payload_at.reserve(page_count);
  for (const auto& page : request.pages) {
    cursor = align16(cursor);
    payload_at.push_back(cursor);
    cursor += page_payload_size(page);
  }
  const std::size_t leaf_table_start = align16(cursor);
  const std::size_t child_start = align16(leaf_table_start + 4 + leaf_total * k_leaf_row);
  std::size_t size = align16(child_start + leaf_total * k_child_record * 2);
  if (size < k_uvd_header_min) size = k_uvd_header_min;

  std::vector<std::byte> out(size, std::byte{0});
  put_u32(out, 0, k_uvd_magic);
  put_u32(out, 8, static_cast<std::uint32_t>(size));
  put_f32(out, 0x0C, 512.0f);
  // Constraint: retail stores three world minimums at 0x14 and three maximums at 0x20, never interleaved pairs.
  for (int axis = 0; axis < 3; ++axis) {
    put_f32(out, 0x14 + static_cast<std::size_t>(axis) * 4, request.world_min[axis]);
    put_f32(out, 0x20 + static_cast<std::size_t>(axis) * 4, request.world_max[axis]);
  }
  put_u32(out, 0x2C, static_cast<std::uint32_t>(page_count * 0x20));
  put_u32(out, 0x30, static_cast<std::uint32_t>(descriptor_start));
  put_u32(out, 0x38, static_cast<std::uint32_t>(page_count));
  put_u32(out, 0x3C, static_cast<std::uint32_t>(descriptor_start + 0x10));
  put_u32(out, 0x7C, static_cast<std::uint32_t>(page_count));
  put_u32(out, 0x80, static_cast<std::uint32_t>(page_entry_start));
  put_u32(out, 0x88, static_cast<std::uint32_t>(descriptor_start + 0x20));
  put_u32(out, 0x8C, static_cast<std::uint32_t>(leaf_total));
  put_u32(out, 0x90, static_cast<std::uint32_t>(leaf_total));
  put_u32(out, 0x94, static_cast<std::uint32_t>(page_count));
  put_u32(out, 0x98, static_cast<std::uint32_t>(descriptor_start + 0x30));
  put_u32(out, 0x9C, static_cast<std::uint32_t>(descriptor_start + 0x40));
  put_u32(out, 0xA0, static_cast<std::uint32_t>(page_entry_start));
  put_u32(out, 0xA4, static_cast<std::uint32_t>(leaf_table_start));
  put_u32(out, 0xA8, static_cast<std::uint32_t>(child_start));
  put_u32(out, 0xAC, static_cast<std::uint32_t>(leaf_total));
  const auto banner = request.banner.empty() ? std::string_view{"T 512.0 SO 128.0 SH 16.000 BF 100 F 0 CS 0.0 - 3.3.17 F 1 0 OG 0"}
                                             : std::string_view{request.banner};
  const std::size_t banner_bytes = std::min(banner.size(), size - k_uvd_banner_offset - 1);
  std::memcpy(out.data() + k_uvd_banner_offset, banner.data(), banner_bytes);

  for (std::size_t page = 0; page < page_count; ++page) {
    const std::size_t at = descriptor_start + page * k_uvd_page_record;
    put_u32(out, at, 3);
    put_u32(out, at + 0x10, 0x7F7FFFFFu);
    put_u32(out, at + 0x20, 1);
    put_f32(out, at + 0x30, 1.0f);
    put_u32(out, at + 0x40, static_cast<std::uint32_t>(page));
  }

  for (std::size_t page = 0; page < page_count; ++page) {
    put_u32(out, page_entry_start + page * 4, static_cast<std::uint32_t>(payload_at[page]));
  }

  std::size_t leaf_index = 0;
  std::size_t child_cursor = child_start;
  for (std::size_t page_index = 0; page_index < page_count; ++page_index) {
    const auto& page = request.pages[page_index];
    const std::size_t at = payload_at[page_index];
    const auto payload = encode_page_payload(page);
    std::memcpy(out.data() + at, payload.data(), payload.size());

    for (const auto& leaf : page.leaves) {
      const std::size_t row = leaf_table_start + 4 + leaf_index * k_leaf_row;
      put_u32(out, row, k_leaf_tag);
      put_u32(out, row + 4, static_cast<std::uint32_t>(child_cursor));
      put_u32(out, row + 8, static_cast<std::uint32_t>(child_cursor + k_child_record));
      put_u32(out, child_cursor, leaf.count);
      put_u32(out, child_cursor + 4, leaf.kind);
      put_u32(out, child_cursor + k_child_record, 0);
      child_cursor += k_child_record * 2;
      ++leaf_index;
    }
  }

  const auto crc = crc32c(std::span<const std::byte>{out}.subspan(8));
  put_u32(out, 4, crc);
  put_u32(out, 8, static_cast<std::uint32_t>(size));
  return out;
}

std::optional<UvdPage> read_uvd_page(std::span<const std::byte> tome, std::size_t page_index) {
  if (tome.size() < k_uvd_first_section + k_page_header) return std::nullopt;
  const auto count = get_u32(tome, 0x38);
  const auto table = get_u32(tome, 0xa0);
  if (page_index >= count || table + 4u * (page_index + 1u) > tome.size()) return std::nullopt;
  const std::size_t at = get_u32(tome, table + static_cast<std::uint32_t>(page_index) * 4u);
  if (at + k_page_header > tome.size()) return std::nullopt;
  UvdPage page;
  for (int axis = 0; axis < 3; ++axis) {
    page.min[axis] = get_f32(tome, at + static_cast<std::size_t>(axis) * 4u);
    page.max[axis] = get_f32(tome, at + 0x0C + static_cast<std::size_t>(axis) * 4u);
  }
  const auto vertices = get_u32(tome, at + 0x34);
  const auto indices = get_u32(tome, at + 0x3C);
  const auto end = at + k_page_header + static_cast<std::size_t>(vertices) * 6u +
                   static_cast<std::size_t>(indices) * 2u + 2u;
  if (end > tome.size()) return std::nullopt;
  page.positions.resize(static_cast<std::size_t>(vertices) * 3u);
  for (std::uint32_t vertex = 0; vertex < vertices; ++vertex) {
    for (int axis = 0; axis < 3; ++axis) {
      std::int16_t code = 0;
      std::memcpy(&code, tome.data() + at + k_page_header + static_cast<std::size_t>(vertex) * 6u +
                         static_cast<std::size_t>(axis) * 2u, 2);
      const float extent = page.max[axis] - page.min[axis];
      page.positions[static_cast<std::size_t>(vertex) * 3u + static_cast<std::size_t>(axis)] =
          page.min[axis] + (static_cast<float>(code) / static_cast<float>(k_uvd_quantisation) * 0.5f + 0.5f) * extent;
    }
  }
  page.indices.resize(indices);
  for (std::uint32_t index = 0; index < indices; ++index) {
    std::uint16_t value = 0;
    std::memcpy(&value, tome.data() + at + k_page_header + static_cast<std::size_t>(vertices) * 6u +
                          static_cast<std::size_t>(index) * 2u, 2);
    page.indices[index] = value;
  }
  return page;
}

std::vector<std::byte> patch_uvd_page(std::span<const std::byte> tome, std::size_t page_index, const UvdPage& page) {
  if (tome.size() < k_uvd_first_section + k_page_header) throw parse_error(0, "tome is shorter than its first section");
  const std::size_t count = get_u32(tome, 0x38);
  const std::size_t table = get_u32(tome, 0xa0);
  const std::size_t leaf_table = get_u32(tome, 0xa4);
  const std::size_t child_block = get_u32(tome, 0xa8);
  if (page_index >= count) throw parse_error(0, "page index is outside the tome");
  if (table + 4u * count > leaf_table || leaf_table + 4u > child_block || child_block > tome.size()) {
    throw parse_error(0, "tome page table, leaf table and child block are not in order");
  }
  const std::size_t table_end = table + 4u * count;

  std::vector<std::vector<std::byte>> payloads(count);
  std::vector<std::size_t> old_offsets(count);
  for (std::size_t index = 0; index < count; ++index) {
    old_offsets[index] = get_u32(tome, table + index * 4u);
    if (old_offsets[index] < table_end || old_offsets[index] + k_page_header > leaf_table) {
      throw parse_error(0, "a page offset is outside the page area");
    }
    const auto length = std::size_t{get_u32(tome, old_offsets[index] + 0x2C) >> 8u};
    if (length < k_page_header || old_offsets[index] + length > leaf_table) {
      throw parse_error(0, "a page payload does not fit before the leaf table");
    }
    payloads[index].assign(tome.begin() + static_cast<std::ptrdiff_t>(old_offsets[index]),
                           tome.begin() + static_cast<std::ptrdiff_t>(old_offsets[index] + length));
  }
  payloads[page_index] = encode_page_payload(page);

  std::size_t cursor = align16(table + 4u * count);
  std::vector<std::size_t> new_offsets(count);
  for (std::size_t index = 0; index < count; ++index) {
    new_offsets[index] = cursor;
    cursor += payloads[index].size();
  }
  const std::size_t new_leaf = align16(cursor);
  const std::ptrdiff_t delta = static_cast<std::ptrdiff_t>(new_leaf) - static_cast<std::ptrdiff_t>(leaf_table);
  const std::size_t new_child = static_cast<std::size_t>(child_block) + static_cast<std::size_t>(delta);
  const std::size_t size = align16(tome.size() + static_cast<std::size_t>(delta));
  if (size > std::numeric_limits<std::uint32_t>::max()) throw parse_error(0, "the patched tome would not fit a 32-bit size");

  std::vector<std::byte> out(size, std::byte{0});
  const std::size_t page_table_end = table + 4u * count;
  std::memcpy(out.data(), tome.data(), std::min(page_table_end, tome.size()));
  for (std::size_t index = 0; index < count; ++index) {
    put_u32(out, table + index * 4u, static_cast<std::uint32_t>(new_offsets[index]));
    std::memcpy(out.data() + new_offsets[index], payloads[index].data(), payloads[index].size());
  }
  // Constraint: leaf rows address the child block, so their two offset words move with it.
  const std::size_t leaf_rows = (child_block - leaf_table - 4u) / k_leaf_row;
  std::memcpy(out.data() + new_leaf, tome.data() + leaf_table, 4u + leaf_rows * k_leaf_row);
  for (std::size_t row = 0; row < leaf_rows; ++row) {
    const std::size_t at = new_leaf + 4u + row * k_leaf_row;
    put_u32(out, at + 4u, get_u32(out, at + 4u) + static_cast<std::uint32_t>(delta));
    put_u32(out, at + 8u, get_u32(out, at + 8u) + static_cast<std::uint32_t>(delta));
  }
  std::memcpy(out.data() + new_child, tome.data() + child_block, tome.size() - child_block);
  put_u32(out, 0xA4, static_cast<std::uint32_t>(new_leaf));
  put_u32(out, 0xA8, static_cast<std::uint32_t>(new_child));
  put_u32(out, 8, static_cast<std::uint32_t>(size));
  const auto crc = crc32c(std::span<const std::byte>{out}.subspan(8));
  put_u32(out, 4, crc);
  return out;
}

}  // namespace fo4::previs


// --- merged from uvd.cpp ---
namespace fo4::previs {
namespace {

std::uint32_t u32le(std::span<const std::byte> data, std::size_t at) {
  std::uint32_t v = 0;
  std::memcpy(&v, data.data() + at, 4);
  return v;
}

std::array<std::uint32_t, 256> build_crc32c_table() {
  std::array<std::uint32_t, 256> table{};
  for (std::uint32_t i = 0; i < 256; ++i) {
    std::uint32_t c = i;
    for (int k = 0; k < 8; ++k) c = (c & 1u) != 0 ? 0x82F63B78u ^ (c >> 1u) : c >> 1u;
    table[i] = c;
  }
  return table;
}

}  // namespace

std::uint32_t crc32c(std::span<const std::byte> data) noexcept {
  static const auto table = build_crc32c_table();
  std::uint32_t crc = 0xFFFFFFFFu;
  for (const auto byte : data) {
    crc = (crc >> 8u) ^ table[(crc ^ std::to_integer<std::uint8_t>(byte)) & 0xFFu];
  }
  return crc ^ 0xFFFFFFFFu;
}

UvdFile parse_uvd(std::span<const std::byte> data) {
  if (data.size() < k_uvd_header_min) throw parse_error(0, "UVD is shorter than its header");
  if (data.size() % 16 != 0) throw parse_error(data.size(), "UVD size is not 16-byte aligned");
  if (u32le(data, 0) != k_uvd_magic) throw parse_error(0, "UVD has a bad magic");
  UvdFile file;
  file.stored_crc = u32le(data, 4);
  file.bytes = data;
  const auto* base = reinterpret_cast<const char*>(data.data() + k_uvd_banner_offset);
  const std::size_t cap = data.size() - k_uvd_banner_offset;
  std::size_t len = 0;
  while (len < cap && base[len] != '\0') ++len;
  if (len == cap) throw parse_error(k_uvd_banner_offset, "UVD banner is not NUL-terminated");
  file.banner = std::string_view(base, len);
  return file;
}

std::vector<std::string> validate_uvd(std::span<const std::byte> data) {
  UvdFile file;
  try {
    file = parse_uvd(data);
  } catch (const std::exception& e) {
    return {e.what()};
  }
  std::vector<std::string> issues;
  if (data.size() % 16 != 0) issues.push_back("UVD size is not 16-byte aligned");
  if (crc32c(file.body()) != file.stored_crc) issues.push_back("UVD CRC-32C mismatch");
  if (file.banner.empty() || file.banner.front() != 'T') issues.push_back("UVD banner is missing");
  return issues;
}

std::vector<std::byte> write_uvd(const UvdWriteRequest& req) {
  const std::size_t body = 8 + req.payload.size();
  std::size_t size = body;
  if (size < k_uvd_header_min) size = k_uvd_header_min;
  if (k_uvd_banner_offset + req.banner.size() + 1 > size) {
    size = k_uvd_banner_offset + req.banner.size() + 1;
  }
  size = (size + 15) & ~std::size_t{15};
  std::vector<std::byte> out(size, std::byte{0});
  out[0] = static_cast<std::byte>(k_uvd_magic & 0xFFu);
  out[1] = static_cast<std::byte>((k_uvd_magic >> 8) & 0xFFu);
  out[2] = static_cast<std::byte>((k_uvd_magic >> 16) & 0xFFu);
  out[3] = static_cast<std::byte>((k_uvd_magic >> 24) & 0xFFu);
  if (!req.payload.empty()) {
    std::memcpy(out.data() + 8, req.payload.data(), req.payload.size());
  }
  std::memcpy(out.data() + k_uvd_banner_offset, req.banner.data(), req.banner.size());
  out[k_uvd_banner_offset + req.banner.size()] = std::byte{0};
  const auto crc = crc32c(std::span<const std::byte>{out}.subspan(8));
  out[4] = static_cast<std::byte>(crc & 0xFFu);
  out[5] = static_cast<std::byte>((crc >> 8) & 0xFFu);
  out[6] = static_cast<std::byte>((crc >> 16) & 0xFFu);
  out[7] = static_cast<std::byte>((crc >> 24) & 0xFFu);
  return out;
}

}  // namespace fo4::previs


// --- merged from xcri.cpp ---
namespace fo4::previs {
namespace {

void append_le(std::vector<std::byte>& out, std::uint32_t v) {
  out.push_back(static_cast<std::byte>(v & 0xFFu));
  out.push_back(static_cast<std::byte>((v >> 8) & 0xFFu));
  out.push_back(static_cast<std::byte>((v >> 16) & 0xFFu));
  out.push_back(static_cast<std::byte>((v >> 24) & 0xFFu));
}

}  // namespace

XcriRaw parse_xcri_bytes(std::span<const std::byte> data, std::uint16_t form_version) {
  if (data.size() < 8) throw parse_error(0, "XCRI is shorter than its counts");
  const auto meshes = std::uint64_t{u32le(data, 0)};
  const auto words = std::uint64_t{u32le(data, 4)};
  const std::uint64_t width = form_version >= k_xcri_min_form_version ? 2 : 1;
  if ((words % width) != 0u) throw parse_error(4, "XCRI reference count must be even");
  if (std::uint64_t{data.size() - 8} != 4u * meshes + 4u * words) {
    throw parse_error(0, "XCRI size does not match its counts");
  }
  XcriRaw out;
  out.one_word_refs = width == 1;
  out.mesh_ids.reserve(static_cast<std::size_t>(meshes));
  for (std::uint64_t i = 0; i < meshes; ++i) {
    out.mesh_ids.push_back(u32le(data, 8 + static_cast<std::size_t>(4 * i)));
  }
  const std::size_t first = 8 + static_cast<std::size_t>(4 * meshes);
  out.refs.reserve(static_cast<std::size_t>(words / width));
  for (std::uint64_t i = 0; i < words / width; ++i) {
    const std::size_t at = first + static_cast<std::size_t>(4 * width * i);
    out.refs.emplace_back(u32le(data, at), width == 2 ? u32le(data, at + 4) : 0u);
  }
  return out;
}

std::vector<std::byte> write_xcri_bytes(const XcriRaw& raw) {
  if (raw.mesh_ids.size() > 0xFFFFFFFFu || raw.refs.size() > 0x7FFFFFFFu) {
    throw parse_error(0, "XCRI table count exceeds u32");
  }
  std::vector<std::byte> out;
  out.reserve(8 + 4 * raw.mesh_ids.size() + 8 * raw.refs.size());
  append_le(out, static_cast<std::uint32_t>(raw.mesh_ids.size()));
  append_le(out, static_cast<std::uint32_t>(raw.refs.size() * (raw.one_word_refs ? 1 : 2)));
  for (const auto id : raw.mesh_ids) append_le(out, id);
  for (const auto& [local, mesh] : raw.refs) {
    append_le(out, local);
    if (!raw.one_word_refs) append_le(out, mesh);
  }
  return out;
}

std::optional<CombinedIndex> decode_combined_index(const env::Environment& env,
                                                   const env::RecordRef& cell_ref) {
  const auto* record = cell_ref.record;
  if (record == nullptr) return std::nullopt;
  const Subrecord* found = nullptr;
  for (const auto& sub : record->subrecords) {
    if (sub.signature == Signature::from_string("XCRI")) {
      if (found != nullptr) throw env::WorldDecodeError("CELL XCRI must appear at most once");
      found = &sub;
    }
  }
  if (found == nullptr) return std::nullopt;
  XcriRaw raw;
  try {
    raw = parse_xcri_bytes(found->data, record->header.form_version);
  } catch (const parse_error& e) {
    throw env::WorldDecodeError(cell_ref.record->form_key.to_string() + " XCRI is malformed: " +
                                 e.parse_message());
  }
  CombinedIndex out;
  out.mesh_ids = raw.mesh_ids;
  out.refs.reserve(raw.refs.size());
  for (const auto& [local, mesh] : raw.refs) {
    const auto key = env.resolve_link(cell_ref, RawFormId{local});
    out.refs.push_back(CombinedReference{mesh, key});
  }
  return out;
}

PackedDate decode_packed_date(std::uint16_t value) noexcept {
  return PackedDate{static_cast<unsigned>(2000 + (value >> 9)), static_cast<unsigned>((value >> 5) & 15u),
                    static_cast<unsigned>(value & 31u)};
}

bool is_precalc_stale(std::uint16_t cell_stamp, std::uint16_t child_date) noexcept {
  if (cell_stamp == 0 || child_date == 0) return false;
  return child_date > cell_stamp;
}

}  // namespace fo4::previs
