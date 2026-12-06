#include "fo4/plugin/navmesh_structure.hpp"
#include "fo4/plugin_core/record_edit.hpp"
#include "fo4/plugin_core/reader.hpp"
#include "fo4/plugin_core/visit.hpp"
#include "fo4/schema/form_link_mixed.hpp"
#include "fo4/schema/scalar.hpp"
#include "fo4/plugin/navmesh_writer.hpp"
#include "fo4/binary/cursor.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <span>
#include <utility>
#include <vector>

namespace fo4 {
namespace {

using Row = std::vector<std::byte>;
using Rows = std::vector<Row>;

constexpr auto k_nvnm = Signature::from_string("NVNM");
constexpr auto k_pnam = Signature::from_string("PNAM");
constexpr auto k_nnam = Signature::from_string("NNAM");
constexpr auto k_mnam = Signature::from_string("MNAM");
constexpr auto k_navm = Signature::from_string("NAVM");
constexpr auto k_navmesh_link = Signature::from_string("NAVM");
constexpr auto k_refr = Signature::from_string("REFR");

enum Block : std::size_t {
  vertex_block,
  triangle_block,
  edge_block,
  door_block,
  cover_block,
  cover_map_block,
  waypoint_block,
  block_count,
};

constexpr std::array<std::size_t, block_count> k_widths{12, 21, 11, 10, 8, 4, 18};
constexpr std::size_t k_head_size = 16;
constexpr std::size_t k_grid_header_size = 36;
constexpr const char* k_referenced = "referenced navmesh element cannot be removed";
constexpr const char* k_inbound_link =
    "an edge link in this plugin points at this triangle or a later one; remove the link first";
constexpr const char* k_inbound_unreadable =
    "cannot remove a triangle while another navmesh in this plugin cannot be read";
constexpr const char* k_lists_present = "navmesh vertex lists must be empty before removing a vertex";
constexpr const char* k_cover_present = "navmesh covers must be removed before removing a vertex";
constexpr const char* k_map_present = "navmesh triangle map must be empty before removing a triangle";
constexpr const char* k_cover_map_present = "navmesh cover map must be empty before this removal";
constexpr const char* k_grid_present = "navmesh grid cells must be empty before removing a triangle";
constexpr const char* k_vertex_cap = "navmesh vertex count is limited to 65535 by u16 references";
constexpr const char* k_triangle_cap = "navmesh triangle count is limited to 32767 by i16 references";
constexpr const char* k_edge_cap = "navmesh edge link count is limited to 32767 by i16 references";
constexpr std::size_t k_max_vertices = 65535;
constexpr std::size_t k_max_indexed = 32767;

struct Geometry {
  std::array<std::byte, k_head_size> head{};
  std::array<Rows, block_count> blocks{};
  std::array<std::byte, k_grid_header_size> grid{};
  std::vector<std::vector<std::uint16_t>> cells;
};

struct Working {
  Geometry geometry;
  bool vertex_lists{false};
  bool triangle_map{false};
};

template <class T> T load(const Row& row, std::size_t at) {
  T value{};
  std::memcpy(&value, row.data() + at, sizeof value);
  return value;
}

template <class T> void store(Row& row, std::size_t at, const T& value) {
  std::memcpy(row.data() + at, &value, sizeof value);
}

void require_finite(float value) {
  if (!std::isfinite(value)) throw schema::ScalarError("navmesh values must be finite");
}

void require_triangle_index(std::int64_t triangle, std::size_t count) {
  if (triangle < 0 || triangle >= static_cast<std::int64_t>(count)) {
    throw schema::ScalarError("navmesh triangle index is out of range");
  }
}

void require_target(Plugin& plugin, const FormKey& target, Signature expected, const char* message) {
  if (target.owner().empty() || target.local().value() == 0) throw schema::ScalarError(message);
  if (target.owner() == plugin.key) {
    const auto* found = find_record(plugin, target);
    if (!found || found->header.signature != expected) throw schema::ScalarError(message);
  }
}

std::uint32_t raw_link(Plugin& plugin, const FormKey& target) {
  return static_cast<std::uint32_t>(encode_plugin_form_id(target, plugin_form_id_context(plugin)).value());
}

bool triangle_edge_is_extra(const Row& row, std::size_t edge) {
  return ((load<std::uint32_t>(row, 17) >> edge) & 1u) != 0;
}

template <class T> void drop_ref(T& value, std::size_t removed, const char* message) {
  const auto current = static_cast<std::int64_t>(value);
  const auto gone = static_cast<std::int64_t>(removed);
  if (current == gone) throw schema::ScalarError(message);
  if (current > gone) value = static_cast<T>(current - 1);
}

template <class T> void drop_ref_at(Row& row, std::size_t at, std::size_t removed, const char* message) {
  auto value = load<T>(row, at);
  drop_ref(value, removed, message);
  store(row, at, value);
}

void erase_row(Rows& rows, std::size_t index) {
  rows.erase(rows.begin() + static_cast<std::ptrdiff_t>(index));
}

Geometry parse_geometry(std::span<const std::byte> data) {
  Geometry g;
  std::size_t cursor = 0;
  const auto read = [&](std::byte* out, std::size_t bytes) {
    if (cursor > data.size() || data.size() - cursor < bytes) {
      throw schema::ScalarError("truncated navmesh geometry");
    }
    if (bytes != 0) std::memcpy(out, data.data() + cursor, bytes);
    cursor += bytes;
  };
  const auto read_count = [&]() {
    std::array<std::byte, 4> raw{};
    read(raw.data(), raw.size());
    std::uint32_t count = 0;
    std::memcpy(&count, raw.data(), raw.size());
    return static_cast<std::size_t>(count);
  };
  read(g.head.data(), g.head.size());
  for (std::size_t b = 0; b < block_count; ++b) {
    const auto count = read_count();
    const auto width = k_widths[b];
    if (count > (data.size() - cursor) / width) throw schema::ScalarError("truncated navmesh geometry");
    auto& rows = g.blocks[b];
    rows.reserve(count);
    for (std::size_t i = 0; i < count; ++i) {
      Row row(width);
      read(row.data(), width);
      rows.push_back(std::move(row));
    }
  }
  read(g.grid.data(), g.grid.size());
  std::uint32_t divisor = 0;
  std::memcpy(&divisor, g.grid.data(), sizeof divisor);
  const auto cell_count = static_cast<std::size_t>(divisor) * divisor;
  for (std::size_t index = 0; index < cell_count; ++index) {
    const auto count = read_count();
    if (count > (data.size() - cursor) / 2) throw schema::ScalarError("truncated navmesh geometry");
    std::vector<std::uint16_t> cell(count);
    if (count != 0) read(reinterpret_cast<std::byte*>(cell.data()), count * 2);
    g.cells.push_back(std::move(cell));
  }
  if (cursor != data.size()) throw schema::ScalarError("trailing navmesh geometry bytes");
  return g;
}

void append_bytes(std::vector<std::byte>& out, const void* source, std::size_t bytes) {
  const auto* begin = static_cast<const std::byte*>(source);
  out.insert(out.end(), begin, begin + bytes);
}

std::vector<std::byte> serialize_geometry(const Geometry& g) {
  std::vector<std::byte> out;
  append_bytes(out, g.head.data(), g.head.size());
  for (const auto& rows : g.blocks) {
    const auto count = static_cast<std::uint32_t>(rows.size());
    append_bytes(out, &count, sizeof count);
    for (const auto& row : rows) out.insert(out.end(), row.begin(), row.end());
  }
  append_bytes(out, g.grid.data(), g.grid.size());
  for (const auto& cell : g.cells) {
    const auto count = static_cast<std::uint32_t>(cell.size());
    append_bytes(out, &count, sizeof count);
    if (!cell.empty()) append_bytes(out, cell.data(), cell.size() * 2);
  }
  return out;
}

void refuse_inbound_edge_links(Plugin& plugin, const FormKey& key, std::size_t index) {
  const auto target = raw_link(plugin, key);
  visit_records(plugin, [&](const Record& record) {
    if (record.header.signature != k_navm) return;
    if (record.undecodable) throw schema::ScalarError(k_inbound_unreadable);
    for (const auto& sub : record.subrecords) {
      if (sub.signature != k_nvnm) continue;
      Geometry geometry;
      try {
        geometry = parse_geometry(sub.data);
      } catch (const schema::ScalarError&) {
        throw schema::ScalarError(k_inbound_unreadable);
      }
      for (const auto& row : geometry.blocks[edge_block]) {
        if (load<std::uint32_t>(row, 4) != target) continue;
        const auto triangle = load<std::int16_t>(row, 8);
        if (triangle >= 0 && static_cast<std::size_t>(triangle) >= index) {
          throw schema::ScalarError(k_inbound_link);
        }
      }
    }
  });
}

template <class Op>
ScalarMutationStatus mutate(Plugin& plugin, const FormKey& key, Op&& op) {
  auto* record = detail::find_mutable_record(plugin, key);
  if (!record) {
    assign_record_form_keys(plugin);
    record = detail::find_mutable_record(plugin, key);
  }
  if (!record) return ScalarMutationStatus::record_missing;
  if (record->header.signature != k_navm) throw schema::ScalarError("navmesh edits require NAVM");
  Subrecord* geometry = nullptr;
  bool vertex_lists = false;
  bool triangle_map = false;
  for (auto& sub : record->subrecords) {
    if (sub.signature == k_nvnm) {
      if (geometry != nullptr) throw schema::ScalarError("duplicate NVNM geometry");
      geometry = &sub;
    } else if (sub.signature == k_pnam || sub.signature == k_nnam) {
      vertex_lists = vertex_lists || !sub.data.empty();
    } else if (sub.signature == k_mnam) {
      triangle_map = triangle_map || !sub.data.empty();
    }
  }
  if (!geometry) return ScalarMutationStatus::subrecord_missing;
  if (record->header.form_version < 128 || !navmesh_mixed_formid_offsets(*record, *geometry)) {
    throw schema::ScalarError("unsupported navmesh geometry layout");
  }
  Working work{parse_geometry(geometry->data), vertex_lists, triangle_map};
  const auto status = op(work);
  if (status != ScalarMutationStatus::updated) return status;
  auto bytes = serialize_geometry(work.geometry);
  Subrecord probe = *geometry;
  probe.data = bytes;
  if (!navmesh_mixed_formid_offsets(*record, probe)) {
    throw schema::ScalarError("navmesh edit would produce an invalid layout");
  }
  geometry->data = std::move(bytes);
  detail::mark_record_modified(plugin, *record);
  return ScalarMutationStatus::updated;
}

ScalarMutationStatus add_vertex(Working& work, const std::array<float, 3>& value) {
  for (const auto component : value) require_finite(component);
  if (work.geometry.blocks[vertex_block].size() >= k_max_vertices) throw schema::ScalarError(k_vertex_cap);
  Row row(k_widths[vertex_block]);
  for (std::size_t i = 0; i < value.size(); ++i) store(row, i * 4, value[i]);
  work.geometry.blocks[vertex_block].push_back(std::move(row));
  return ScalarMutationStatus::updated;
}

ScalarMutationStatus remove_vertex(Working& work, std::size_t index) {
  auto& g = work.geometry;
  if (index >= g.blocks[vertex_block].size()) return ScalarMutationStatus::subrecord_missing;
  if (work.vertex_lists) throw schema::ScalarError(k_lists_present);
  if (!g.blocks[cover_block].empty()) throw schema::ScalarError(k_cover_present);
  for (auto& row : g.blocks[triangle_block]) {
    for (std::size_t i = 0; i < 3; ++i) drop_ref_at<std::uint16_t>(row, i * 2, index, k_referenced);
  }
  erase_row(g.blocks[vertex_block], index);
  return ScalarMutationStatus::updated;
}

ScalarMutationStatus add_triangle(Working& work, const NavmeshTriangle& value) {
  require_finite(value.clearance);
  const auto& g = work.geometry;
  const auto vertex_count = g.blocks[vertex_block].size();
  const auto triangle_count = g.blocks[triangle_block].size();
  const auto edge_count = g.blocks[edge_block].size();
  if (triangle_count >= k_max_indexed) throw schema::ScalarError(k_triangle_cap);
  for (const auto vertex : value.vertices) {
    if (static_cast<std::size_t>(vertex) >= vertex_count) throw schema::ScalarError("triangle vertex is out of range");
  }
  for (std::size_t i = 0; i < 3; ++i) {
    const bool extra = value.edge_is_extra(i);
    const auto limit = static_cast<std::int64_t>(extra ? edge_count : triangle_count);
    const std::int64_t low = extra ? 0 : -1;
    const auto edge = static_cast<std::int64_t>(value.edges[i]);
    if (edge < low || edge >= limit) throw schema::ScalarError("triangle edge is out of range");
  }
  Row row(k_widths[triangle_block]);
  for (std::size_t i = 0; i < 3; ++i) {
    store(row, i * 2, value.vertices[i]);
    store(row, 6 + i * 2, value.edges[i]);
  }
  store(row, 12, value.clearance);
  store(row, 16, static_cast<std::uint8_t>(value.traversal));
  store(row, 17, value.flags);
  work.geometry.blocks[triangle_block].push_back(std::move(row));
  return ScalarMutationStatus::updated;
}

ScalarMutationStatus remove_triangle(Working& work, std::size_t index) {
  auto& g = work.geometry;
  auto& triangles = g.blocks[triangle_block];
  if (index >= triangles.size()) return ScalarMutationStatus::subrecord_missing;
  if (work.triangle_map) throw schema::ScalarError(k_map_present);
  if (!g.blocks[cover_map_block].empty()) throw schema::ScalarError(k_cover_map_present);
  for (const auto& cell : g.cells) {
    if (!cell.empty()) throw schema::ScalarError(k_grid_present);
  }
  for (std::size_t t = 0; t < triangles.size(); ++t) {
    if (t == index) continue;
    for (std::size_t i = 0; i < 3; ++i) {
      if (!triangle_edge_is_extra(triangles[t], i)) drop_ref_at<std::int16_t>(triangles[t], 6 + i * 2, index, k_referenced);
    }
  }
  for (auto& row : g.blocks[door_block]) drop_ref_at<std::int16_t>(row, 0, index, k_referenced);
  for (auto& row : g.blocks[waypoint_block]) drop_ref_at<std::int16_t>(row, 12, index, k_referenced);
  erase_row(triangles, index);
  return ScalarMutationStatus::updated;
}

ScalarMutationStatus add_edge_link(Working& work, Plugin& plugin, const NavmeshEdgeLink& value) {
  if (value.type > 2) throw schema::ScalarError("navmesh edge link type must be 0, 1 or 2");
  if (value.edge > 2) throw schema::ScalarError("navmesh edge link edge must be 0, 1 or 2");
  if (value.triangle < 0) throw schema::ScalarError("navmesh edge link triangle must not be negative");
  if (work.geometry.blocks[edge_block].size() >= k_max_indexed) throw schema::ScalarError(k_edge_cap);
  require_target(plugin, value.navmesh, k_navmesh_link, "navmesh edge link target must be a NAVM");
  Row row(k_widths[edge_block]);
  store(row, 0, value.type);
  store(row, 4, raw_link(plugin, value.navmesh));
  store(row, 8, value.triangle);
  store(row, 10, value.edge);
  work.geometry.blocks[edge_block].push_back(std::move(row));
  return ScalarMutationStatus::updated;
}

ScalarMutationStatus remove_edge_link(Working& work, std::size_t index) {
  auto& g = work.geometry;
  if (index >= g.blocks[edge_block].size()) return ScalarMutationStatus::subrecord_missing;
  for (auto& row : g.blocks[triangle_block]) {
    for (std::size_t i = 0; i < 3; ++i) {
      if (triangle_edge_is_extra(row, i)) drop_ref_at<std::int16_t>(row, 6 + i * 2, index, k_referenced);
    }
  }
  erase_row(g.blocks[edge_block], index);
  return ScalarMutationStatus::updated;
}

ScalarMutationStatus add_door(Working& work, Plugin& plugin, const NavmeshDoorLink& value) {
  require_triangle_index(value.triangle, work.geometry.blocks[triangle_block].size());
  require_target(plugin, value.door, k_refr, "navmesh door target must be a REFR");
  Row row(k_widths[door_block]);
  store(row, 0, value.triangle);
  store(row, 2, value.crc);
  store(row, 6, raw_link(plugin, value.door));
  work.geometry.blocks[door_block].push_back(std::move(row));
  return ScalarMutationStatus::updated;
}

ScalarMutationStatus remove_door(Working& work, std::size_t index) {
  auto& doors = work.geometry.blocks[door_block];
  if (index >= doors.size()) return ScalarMutationStatus::subrecord_missing;
  erase_row(doors, index);
  return ScalarMutationStatus::updated;
}

ScalarMutationStatus add_cover(Working& work, const NavmeshCover& value) {
  const auto vertex_count = work.geometry.blocks[vertex_block].size();
  for (const auto vertex : value.vertices) {
    if (static_cast<std::size_t>(vertex) >= vertex_count) throw schema::ScalarError("navmesh cover vertex is out of range");
  }
  Row row(k_widths[cover_block]);
  store(row, 0, value.vertices[0]);
  store(row, 2, value.vertices[1]);
  for (std::size_t i = 0; i < value.data.size(); ++i) row[4 + i] = std::byte{value.data[i]};
  work.geometry.blocks[cover_block].push_back(std::move(row));
  return ScalarMutationStatus::updated;
}

ScalarMutationStatus remove_cover(Working& work, std::size_t index) {
  auto& g = work.geometry;
  if (index >= g.blocks[cover_block].size()) return ScalarMutationStatus::subrecord_missing;
  if (!g.blocks[cover_map_block].empty()) throw schema::ScalarError(k_cover_map_present);
  erase_row(g.blocks[cover_block], index);
  return ScalarMutationStatus::updated;
}

ScalarMutationStatus add_cover_map(Working& work, const NavmeshCoverMap& value) {
  const auto& g = work.geometry;
  if (static_cast<std::size_t>(value.cover) >= g.blocks[cover_block].size()) {
    throw schema::ScalarError("navmesh cover map cover is out of range");
  }
  if (static_cast<std::size_t>(value.triangle) >= g.blocks[triangle_block].size()) {
    throw schema::ScalarError("navmesh cover map triangle is out of range");
  }
  Row row(k_widths[cover_map_block]);
  store(row, 0, value.cover);
  store(row, 2, value.triangle);
  work.geometry.blocks[cover_map_block].push_back(std::move(row));
  return ScalarMutationStatus::updated;
}

ScalarMutationStatus remove_cover_map(Working& work, std::size_t index) {
  auto& g = work.geometry;
  if (index >= g.blocks[cover_map_block].size()) return ScalarMutationStatus::subrecord_missing;
  erase_row(g.blocks[cover_map_block], index);
  return ScalarMutationStatus::updated;
}

ScalarMutationStatus add_waypoint(Working& work, const NavmeshWaypoint& value) {
  for (const auto component : value.position) require_finite(component);
  require_triangle_index(value.triangle, work.geometry.blocks[triangle_block].size());
  Row row(k_widths[waypoint_block]);
  for (std::size_t i = 0; i < value.position.size(); ++i) store(row, i * 4, value.position[i]);
  store(row, 12, value.triangle);
  store(row, 14, value.flags);
  work.geometry.blocks[waypoint_block].push_back(std::move(row));
  return ScalarMutationStatus::updated;
}

ScalarMutationStatus remove_waypoint(Working& work, std::size_t index) {
  auto& waypoints = work.geometry.blocks[waypoint_block];
  if (index >= waypoints.size()) return ScalarMutationStatus::subrecord_missing;
  erase_row(waypoints, index);
  return ScalarMutationStatus::updated;
}

}

ScalarMutationStatus add_navmesh_vertex(Plugin& plugin, const FormKey& key, const std::array<float, 3>& value) {
  return mutate(plugin, key, [&](Working& work) { return add_vertex(work, value); });
}

ScalarMutationStatus remove_navmesh_vertex(Plugin& plugin, const FormKey& key, std::size_t index) {
  return mutate(plugin, key, [&](Working& work) { return remove_vertex(work, index); });
}

ScalarMutationStatus add_navmesh_triangle(Plugin& plugin, const FormKey& key, const NavmeshTriangle& value) {
  return mutate(plugin, key, [&](Working& work) { return add_triangle(work, value); });
}

ScalarMutationStatus remove_navmesh_triangle(Plugin& plugin, const FormKey& key, std::size_t index) {
  return mutate(plugin, key, [&](Working& work) {
    if (index < work.geometry.blocks[triangle_block].size()) refuse_inbound_edge_links(plugin, key, index);
    return remove_triangle(work, index);
  });
}

ScalarMutationStatus add_navmesh_edge_link(Plugin& plugin, const FormKey& key, const NavmeshEdgeLink& value) {
  return mutate(plugin, key, [&](Working& work) { return add_edge_link(work, plugin, value); });
}

ScalarMutationStatus remove_navmesh_edge_link(Plugin& plugin, const FormKey& key, std::size_t index) {
  return mutate(plugin, key, [&](Working& work) { return remove_edge_link(work, index); });
}

ScalarMutationStatus add_navmesh_door(Plugin& plugin, const FormKey& key, const NavmeshDoorLink& value) {
  return mutate(plugin, key, [&](Working& work) { return add_door(work, plugin, value); });
}

ScalarMutationStatus remove_navmesh_door(Plugin& plugin, const FormKey& key, std::size_t index) {
  return mutate(plugin, key, [&](Working& work) { return remove_door(work, index); });
}

ScalarMutationStatus add_navmesh_cover(Plugin& plugin, const FormKey& key, const NavmeshCover& value) {
  return mutate(plugin, key, [&](Working& work) { return add_cover(work, value); });
}

ScalarMutationStatus remove_navmesh_cover(Plugin& plugin, const FormKey& key, std::size_t index) {
  return mutate(plugin, key, [&](Working& work) { return remove_cover(work, index); });
}

ScalarMutationStatus add_navmesh_cover_map(Plugin& plugin, const FormKey& key, const NavmeshCoverMap& value) {
  return mutate(plugin, key, [&](Working& work) { return add_cover_map(work, value); });
}

ScalarMutationStatus remove_navmesh_cover_map(Plugin& plugin, const FormKey& key, std::size_t index) {
  return mutate(plugin, key, [&](Working& work) { return remove_cover_map(work, index); });
}

ScalarMutationStatus add_navmesh_waypoint(Plugin& plugin, const FormKey& key, const NavmeshWaypoint& value) {
  return mutate(plugin, key, [&](Working& work) { return add_waypoint(work, value); });
}

ScalarMutationStatus remove_navmesh_waypoint(Plugin& plugin, const FormKey& key, std::size_t index) {
  return mutate(plugin, key, [&](Working& work) { return remove_waypoint(work, index); });
}

}

namespace fo4 {
namespace {

using Bytes = std::vector<std::byte>;

constexpr auto k_navi = Signature::from_string("NAVI");
constexpr auto k_nver = Signature::from_string("NVER");
constexpr auto k_nvmi = Signature::from_string("NVMI");
constexpr auto k_nvsi = Signature::from_string("NVSI");
constexpr auto k_nvpp = Signature::from_string("NVPP");
constexpr auto k_wrld = Signature::from_string("WRLD");
constexpr auto k_cell = Signature::from_string("CELL");

constexpr std::size_t k_none = static_cast<std::size_t>(-1);
constexpr std::size_t k_nvmi_scalars = 24;
constexpr std::uint32_t k_anchor_flag = 0x40;
constexpr const char* k_anchor_refused =
    "navi anchor infos cannot be added or removed; their count sets the NVPP list index";
constexpr const char* k_island_refused = "navi info island data cannot be authored yet";
constexpr const char* k_duplicate_info = "navi info already exists for this navmesh";
constexpr const char* k_duplicate_nvsi = "navi deleted-navmesh list must be a single NVSI subrecord";
constexpr const char* k_duplicate_nvpp = "navi path list must be a single NVPP subrecord";
constexpr const char* k_empty_path = "navi path needs at least one navmesh";
constexpr const char* k_path_layout = "unsupported NVPP layout";

template <class T> void append(Bytes& out, const T& value) {
  const auto* begin = reinterpret_cast<const std::byte*>(&value);
  out.insert(out.end(), begin, begin + sizeof value);
}

template <class T> void insert_value(Bytes& data, std::size_t at, const T& value) {
  Bytes bytes;
  append(bytes, value);
  data.insert(data.begin() + static_cast<std::ptrdiff_t>(at), bytes.begin(), bytes.end());
}

void erase_bytes(Bytes& data, std::size_t at, std::size_t count) {
  data.erase(data.begin() + static_cast<std::ptrdiff_t>(at),
             data.begin() + static_cast<std::ptrdiff_t>(at + count));
}

void require_size(const Bytes& data, std::size_t size) {
  if (data.size() < size) throw schema::ScalarError("unsupported NAVI layout");
}

void require_navi_finite(float value) {
  if (!std::isfinite(value)) throw schema::ScalarError("navi values must be finite");
}

bool is_null(const FormKey& key) {
  return key.owner().empty() || key.local().value() == 0;
}

void require_navi_version(const Record& record) {
  const Subrecord* version = nullptr;
  for (const auto& sub : record.subrecords) {
    if (sub.signature != k_nver) continue;
    if (version) throw schema::ScalarError("duplicate NVER");
    version = &sub;
  }
  if (!version || version->data.size() != 4 || load<std::uint32_t>(version->data, 0) != 15) {
    throw schema::ScalarError("NAVI version 15 required");
  }
}

std::size_t nvmi_position(const Record& record, std::size_t index) {
  std::size_t seen = 0;
  for (std::size_t i = 0; i < record.subrecords.size(); ++i) {
    if (record.subrecords[i].signature != k_nvmi) continue;
    if (seen++ == index) return i;
  }
  return k_none;
}

std::size_t nvsi_position(const Record& record) {
  std::size_t found = k_none;
  for (std::size_t i = 0; i < record.subrecords.size(); ++i) {
    if (record.subrecords[i].signature != k_nvsi) continue;
    if (found != k_none) throw schema::ScalarError(k_duplicate_nvsi);
    found = i;
  }
  return found;
}

std::size_t nvpp_position(const Record& record) {
  std::size_t found = k_none;
  for (std::size_t i = 0; i < record.subrecords.size(); ++i) {
    if (record.subrecords[i].signature != k_nvpp) continue;
    if (found != k_none) throw schema::ScalarError(k_duplicate_nvpp);
    found = i;
  }
  return found;
}

struct PathLayout {
  std::uint32_t paths;
  std::size_t anchors_at;
  std::vector<std::size_t> offsets;
};

PathLayout scan_paths(const Bytes& data) {
  require_size(data, 4);
  PathLayout out{};
  out.paths = load<std::uint32_t>(data, 0);
  std::size_t at = 4;
  out.offsets.reserve(out.paths);
  for (std::uint32_t i = 0; i < out.paths; ++i) {
    require_size(data, at + 4);
    out.offsets.push_back(at);
    const auto length = load<std::uint32_t>(data, at);
    at += 4;
    if (length > (data.size() - at) / 4) throw schema::ScalarError(k_path_layout);
    at += static_cast<std::size_t>(length) * 4;
  }
  require_size(data, at + 4);
  out.anchors_at = at;
  const auto anchors = load<std::uint32_t>(data, at);
  if (anchors > (data.size() - at - 4) / 8) throw schema::ScalarError(k_path_layout);
  if (at + 4 + static_cast<std::size_t>(anchors) * 8 != data.size()) {
    throw schema::ScalarError(k_path_layout);
  }
  return out;
}

struct ListSpan {
  std::size_t count_at;
  std::size_t width;
  std::uint32_t count;
};

std::size_t list_index(NaviLinkKind kind) {
  switch (kind) {
    case NaviLinkKind::edge: return 0;
    case NaviLinkKind::preferred_edge: return 1;
    case NaviLinkKind::door: return 2;
  }
  throw schema::ScalarError("invalid NAVI link kind");
}

ListSpan locate_list(const Bytes& data, std::size_t which) {
  require_size(data, k_nvmi_scalars);
  std::size_t at = k_nvmi_scalars;
  for (std::size_t list = 0; list <= which; ++list) {
    const std::size_t width = list == 2 ? 8 : 4;
    require_size(data, at + 4);
    const auto count = load<std::uint32_t>(data, at);
    if (count > (data.size() - at - 4) / width) throw schema::ScalarError("unsupported NAVI layout");
    if (list == which) return {at, width, count};
    at += 4 + static_cast<std::size_t>(count) * width;
  }
  throw schema::ScalarError("unsupported NAVI layout");
}

void append_parent(Bytes& out, Plugin& plugin, const NavmeshParent& parent) {
  append(out, parent.crc);
  if (is_null(parent.world)) {
    require_target(plugin, parent.cell, k_cell, "navi parent CELL must be a CELL");
    append(out, std::uint32_t{0});
    append(out, raw_link(plugin, parent.cell));
    return;
  }
  require_target(plugin, parent.world, k_wrld, "navi parent world must be a WRLD");
  append(out, raw_link(plugin, parent.world));
  append(out, parent.grid_y);
  append(out, parent.grid_x);
}

Bytes build_info(Plugin& plugin, const NavmeshInfo& value) {
  if (value.has_island || !value.island.empty()) throw schema::ScalarError(k_island_refused);
  for (const auto component : value.location) require_navi_finite(component);
  require_navi_finite(value.preferred);
  require_target(plugin, value.navmesh, k_navm, "navi navmesh must be a NAVM");
  if ((value.flags & k_anchor_flag) != 0) throw schema::ScalarError(k_anchor_refused);
  Bytes out;
  append(out, raw_link(plugin, value.navmesh));
  append(out, value.flags);
  for (const auto component : value.location) append(out, component);
  append(out, value.preferred);
  for (const auto* list : {&value.edges, &value.preferred_edges}) {
    append(out, static_cast<std::uint32_t>(list->size()));
    for (const auto& target : *list) {
      require_target(plugin, target, k_navm, "navi edge link must be a NAVM");
      append(out, raw_link(plugin, target));
    }
  }
  append(out, static_cast<std::uint32_t>(value.doors.size()));
  for (const auto& door : value.doors) {
    require_target(plugin, door.door, k_refr, "navi door link must be a REFR");
    append(out, door.crc);
    append(out, raw_link(plugin, door.door));
  }
  append(out, std::uint8_t{0});
  append_parent(out, plugin, value.parent);
  return out;
}

template <class Op>
ScalarMutationStatus mutate_navi(Plugin& plugin, const FormKey& key, Op&& op) {
  auto* record = detail::find_mutable_record(plugin, key);
  if (!record) {
    assign_record_form_keys(plugin);
    record = detail::find_mutable_record(plugin, key);
  }
  if (!record) return ScalarMutationStatus::record_missing;
  if (record->header.signature != k_navi) throw schema::ScalarError("NAVI record required");
  require_navi_version(*record);
  if (record->header.form_version < 128) throw schema::ScalarError("unsupported NAVI layout");
  Record candidate = *record;
  const auto status = op(candidate);
  if (status != ScalarMutationStatus::updated) return status;
  for (const auto& sub : candidate.subrecords) {
    if ((sub.signature == k_nvmi || sub.signature == k_nvsi) && !navmesh_mixed_formid_offsets(candidate, sub)) {
      throw schema::ScalarError("navi edit would produce an invalid layout");
    }
  }
  *record = std::move(candidate);
  detail::mark_record_modified(plugin, *record);
  return ScalarMutationStatus::updated;
}

}

ScalarMutationStatus add_navi_info(Plugin& plugin, const FormKey& key, const NavmeshInfo& value) {
  return mutate_navi(plugin, key, [&](Record& record) {
    const auto payload = build_info(plugin, value);
    const auto navmesh = raw_link(plugin, value.navmesh);
    for (const auto& sub : record.subrecords) {
      if (sub.signature == k_nvmi && sub.data.size() >= 4 && load<std::uint32_t>(sub.data, 0) == navmesh) {
        throw schema::ScalarError(k_duplicate_info);
      }
    }
    std::size_t at = 0;
    for (std::size_t i = 0; i < record.subrecords.size(); ++i) {
      const auto signature = record.subrecords[i].signature;
      if (signature == k_nver || signature == k_nvmi) at = i + 1;
    }
    record.subrecords.insert(record.subrecords.begin() + static_cast<std::ptrdiff_t>(at),
                             Subrecord{k_nvmi, payload, false});
    return ScalarMutationStatus::updated;
  });
}

ScalarMutationStatus remove_navi_info(Plugin& plugin, const FormKey& key, std::size_t info_index) {
  return mutate_navi(plugin, key, [&](Record& record) {
    const auto pos = nvmi_position(record, info_index);
    if (pos == k_none) return ScalarMutationStatus::subrecord_missing;
    const auto& data = record.subrecords[pos].data;
    require_size(data, 8);
    if ((load<std::uint32_t>(data, 4) & k_anchor_flag) != 0) throw schema::ScalarError(k_anchor_refused);
    record.subrecords.erase(record.subrecords.begin() + static_cast<std::ptrdiff_t>(pos));
    return ScalarMutationStatus::updated;
  });
}

ScalarMutationStatus add_navi_link(Plugin& plugin, const FormKey& key, std::size_t info_index,
                                   NaviLinkKind kind, const FormKey& navmesh) {
  if (kind == NaviLinkKind::door) throw schema::ScalarError("navi door links use add_navi_door");
  return mutate_navi(plugin, key, [&](Record& record) {
    require_target(plugin, navmesh, k_navm, "navi edge link must be a NAVM");
    const auto pos = nvmi_position(record, info_index);
    if (pos == k_none) return ScalarMutationStatus::subrecord_missing;
    auto& data = record.subrecords[pos].data;
    const auto list = locate_list(data, list_index(kind));
    insert_value(data, list.count_at + 4 + static_cast<std::size_t>(list.count) * list.width,
                 raw_link(plugin, navmesh));
    store(data, list.count_at, static_cast<std::uint32_t>(list.count + 1));
    return ScalarMutationStatus::updated;
  });
}

ScalarMutationStatus add_navi_door(Plugin& plugin, const FormKey& key, std::size_t info_index,
                                   const NaviDoorLink& door) {
  return mutate_navi(plugin, key, [&](Record& record) {
    require_target(plugin, door.door, k_refr, "navi door link must be a REFR");
    const auto pos = nvmi_position(record, info_index);
    if (pos == k_none) return ScalarMutationStatus::subrecord_missing;
    auto& data = record.subrecords[pos].data;
    const auto list = locate_list(data, list_index(NaviLinkKind::door));
    const auto at = list.count_at + 4 + static_cast<std::size_t>(list.count) * list.width;
    insert_value(data, at, door.crc);
    insert_value(data, at + 4, raw_link(plugin, door.door));
    store(data, list.count_at, static_cast<std::uint32_t>(list.count + 1));
    return ScalarMutationStatus::updated;
  });
}

ScalarMutationStatus remove_navi_link(Plugin& plugin, const FormKey& key, std::size_t info_index,
                                      NaviLinkKind kind, std::size_t index) {
  return mutate_navi(plugin, key, [&](Record& record) {
    const auto pos = nvmi_position(record, info_index);
    if (pos == k_none) return ScalarMutationStatus::subrecord_missing;
    auto& data = record.subrecords[pos].data;
    const auto list = locate_list(data, list_index(kind));
    if (index >= static_cast<std::size_t>(list.count)) return ScalarMutationStatus::subrecord_missing;
    erase_bytes(data, list.count_at + 4 + index * list.width, list.width);
    store(data, list.count_at, static_cast<std::uint32_t>(list.count - 1));
    return ScalarMutationStatus::updated;
  });
}

ScalarMutationStatus add_navi_deleted(Plugin& plugin, const FormKey& key, const FormKey& navmesh) {
  return mutate_navi(plugin, key, [&](Record& record) {
    require_target(plugin, navmesh, k_navm, "navi deleted navmesh must be a NAVM");
    Bytes entry(4);
    store(entry, 0, raw_link(plugin, navmesh));
    const auto pos = nvsi_position(record);
    if (pos == k_none) {
      record.subrecords.push_back(Subrecord{k_nvsi, std::move(entry), false});
    } else {
      auto& data = record.subrecords[pos].data;
      data.insert(data.end(), entry.begin(), entry.end());
    }
    return ScalarMutationStatus::updated;
  });
}

ScalarMutationStatus remove_navi_deleted(Plugin& plugin, const FormKey& key, std::size_t index) {
  return mutate_navi(plugin, key, [&](Record& record) {
    const auto pos = nvsi_position(record);
    if (pos == k_none) return ScalarMutationStatus::subrecord_missing;
    auto& data = record.subrecords[pos].data;
    if (index >= data.size() / 4) return ScalarMutationStatus::subrecord_missing;
    erase_bytes(data, index * 4, 4);
    if (data.empty()) record.subrecords.erase(record.subrecords.begin() + static_cast<std::ptrdiff_t>(pos));
    return ScalarMutationStatus::updated;
  });
}

ScalarMutationStatus add_navi_path(Plugin& plugin, const FormKey& key, const std::vector<FormKey>& links) {
  if (links.empty()) throw schema::ScalarError(k_empty_path);
  return mutate_navi(plugin, key, [&](Record& record) {
    for (const auto& link : links) require_target(plugin, link, k_navm, "navi path link must be a NAVM");
    const auto pos = nvpp_position(record);
    if (pos == k_none) return ScalarMutationStatus::subrecord_missing;
    auto& data = record.subrecords[pos].data;
    const auto layout = scan_paths(data);
    Bytes entry;
    entry.reserve(4 + links.size() * 4);
    append(entry, static_cast<std::uint32_t>(links.size()));
    for (const auto& link : links) append(entry, raw_link(plugin, link));
    data.insert(data.begin() + static_cast<std::ptrdiff_t>(layout.anchors_at), entry.begin(), entry.end());
    store(data, 0, static_cast<std::uint32_t>(layout.paths + 1));
    return ScalarMutationStatus::updated;
  });
}

ScalarMutationStatus remove_navi_path(Plugin& plugin, const FormKey& key, std::size_t path) {
  return mutate_navi(plugin, key, [&](Record& record) {
    const auto pos = nvpp_position(record);
    if (pos == k_none) return ScalarMutationStatus::subrecord_missing;
    auto& data = record.subrecords[pos].data;
    const auto layout = scan_paths(data);
    if (path >= layout.offsets.size()) return ScalarMutationStatus::subrecord_missing;
    const auto begin = layout.offsets[path];
    const auto end = path + 1 < layout.offsets.size() ? layout.offsets[path + 1] : layout.anchors_at;
    erase_bytes(data, begin, end - begin);
    store(data, 0, static_cast<std::uint32_t>(layout.paths - 1));
    return ScalarMutationStatus::updated;
  });
}

}

namespace fo4 {
namespace {

template<class T> void store(std::span<std::byte> data, std::size_t at, const T& value) {
  std::memcpy(data.data() + at, &value, sizeof(value));
}

void finite(float value) {
  if (!std::isfinite(value)) throw schema::ScalarError("navmesh values must be finite");
}

ScalarMutationStatus edit(Plugin& plugin, const FormKey& key, std::size_t block,
                          std::size_t index, auto&& patch) {
  auto* record = detail::find_mutable_record(plugin, key);
  if (!record) {
    assign_record_form_keys(plugin);
    record = detail::find_mutable_record(plugin, key);
  }
  if (!record) return ScalarMutationStatus::record_missing;
  if (record->header.signature != Signature::from_string("NAVM")) {
    throw schema::ScalarError("navmesh edits require NAVM");
  }
  Subrecord* geometry = nullptr;
  for (auto& sub : record->subrecords) {
    if (sub.signature != Signature::from_string("NVNM")) continue;
    if (geometry) throw schema::ScalarError("duplicate NVNM geometry");
    geometry = &sub;
  }
  if (!geometry) return ScalarMutationStatus::subrecord_missing;
  binary::Cursor cursor(geometry->data);
  if (record->header.form_version < 128 || cursor.remaining() < 4 || cursor.read_u32() != 15 ||
      !navmesh_mixed_formid_offsets(*record, *geometry)) {
    throw schema::ScalarError("unsupported navmesh geometry layout");
  }
  cursor.read_bytes(12);
  const std::size_t widths[] = {12, 21, 11, 10};
  std::array<std::size_t, 4> counts{};
  std::array<std::size_t, 4> starts{};
  counts[0] = cursor.read_u32();
  starts[0] = cursor.position();
  for (std::size_t b = 0; b < 3; ++b) {
    cursor.read_bytes(counts[b] * widths[b]);
    counts[b + 1] = cursor.read_u32();
    starts[b + 1] = cursor.position();
  }
  if (index >= counts[block]) return ScalarMutationStatus::subrecord_missing;
  const auto at = starts[block] + index * widths[block];
  std::vector<std::byte> candidate(geometry->data.begin() + at,
                                 geometry->data.begin() + at + widths[block]);
  patch(std::span{candidate}, counts);
  if (std::equal(candidate.begin(), candidate.end(), geometry->data.begin() + at)) {
    return ScalarMutationStatus::unchanged;
  }
  std::copy(candidate.begin(), candidate.end(), geometry->data.begin() + at);
  detail::mark_record_modified(plugin, *record);
  return ScalarMutationStatus::updated;
}

}

ScalarMutationStatus set_navi_path_link(Plugin& plugin, const FormKey& key, std::size_t path,
                                        std::size_t index, const FormKey& target) {
  auto* record = detail::find_mutable_record(plugin, key);
  if (!record) { assign_record_form_keys(plugin); record = detail::find_mutable_record(plugin, key); }
  if (!record) return ScalarMutationStatus::record_missing;
  if (record->header.signature != Signature::from_string("NAVI")) throw schema::ScalarError("NAVI record required");
  Subrecord* paths = nullptr;
  const Subrecord* version = nullptr;
  for (auto& sub : record->subrecords) {
    if (sub.signature == Signature::from_string("NVER")) {
      if (version) throw schema::ScalarError("duplicate NVER");
      version = &sub;
    }
    if (sub.signature == Signature::from_string("NVPP")) {
      if (paths) throw schema::ScalarError("duplicate NVPP");
      paths = &sub;
    }
  }
  if (!version || version->data.size() != 4 || binary::Cursor(version->data).read_u32() != 15)
    throw schema::ScalarError("NAVI version 15 required");
  if (!paths) return ScalarMutationStatus::subrecord_missing;
  if (!navmesh_mixed_formid_offsets(*record, *paths)) throw schema::ScalarError("unsupported NVPP layout");
  binary::Cursor cursor(paths->data);
  const auto count = cursor.read_u32();
  if (path >= count) return ScalarMutationStatus::subrecord_missing;
  for (std::size_t i = 0; i < path; ++i) {
    const auto length = cursor.read_u32();
    cursor.read_bytes(static_cast<std::size_t>(length) * 4);
  }
  const auto length = cursor.read_u32();
  if (index >= length) return ScalarMutationStatus::subrecord_missing;
  const auto offset = cursor.position() + index * 4;
  if (target.owner().empty() || target.local().value() == 0) throw schema::ScalarError("path target cannot be null");
  if (target.owner() == plugin.key) {
    const auto* local = find_record(plugin, target);
    if (!local || local->header.signature != Signature::from_string("NAVM"))
      throw schema::ScalarError("local path target must be NAVM");
  }
  const auto raw = encode_plugin_form_id(target, plugin_form_id_context(plugin)).value();
  std::uint32_t old = 0;
  std::memcpy(&old, paths->data.data() + offset, 4);
  if (old == raw) return ScalarMutationStatus::unchanged;
  store(std::span{paths->data}, offset, raw);
  detail::mark_record_modified(plugin, *record);
  return ScalarMutationStatus::updated;
}

ScalarMutationStatus set_navi_link(Plugin& plugin, const FormKey& key, std::size_t info_index,
                                   NaviLinkKind kind, std::size_t index, const FormKey& target) {
  auto* record = detail::find_mutable_record(plugin, key);
  if (!record) { assign_record_form_keys(plugin); record = detail::find_mutable_record(plugin, key); }
  if (!record) return ScalarMutationStatus::record_missing;
  if (record->header.signature != Signature::from_string("NAVI")) throw schema::ScalarError("NAVI record required");
  Subrecord* info = nullptr;
  const Subrecord* version = nullptr;
  std::size_t seen = 0;
  for (auto& sub : record->subrecords) {
    if (sub.signature == Signature::from_string("NVER")) {
      if (version) throw schema::ScalarError("duplicate NVER");
      version = &sub;
    }
    if (sub.signature == Signature::from_string("NVMI") && seen++ == info_index) info = &sub;
  }
  if (!version || version->data.size() != 4 || binary::Cursor(version->data).read_u32() != 15)
    throw schema::ScalarError("NAVI version 15 required");
  if (!info) return ScalarMutationStatus::subrecord_missing;
  if (!navmesh_mixed_formid_offsets(*record, *info)) throw schema::ScalarError("unsupported NVMI layout");
  if (kind != NaviLinkKind::edge && kind != NaviLinkKind::preferred_edge && kind != NaviLinkKind::door)
    throw schema::ScalarError("invalid NAVI link kind");
  binary::Cursor cursor(info->data);
  cursor.read_bytes(24);
  std::size_t at = 0;
  for (auto current : {NaviLinkKind::edge, NaviLinkKind::preferred_edge, NaviLinkKind::door}) {
    const auto count = cursor.read_u32();
    const std::size_t width = current == NaviLinkKind::door ? 8 : 4;
    if (kind == current) {
      if (index >= count) return ScalarMutationStatus::subrecord_missing;
      at = cursor.position() + index * width + (current == NaviLinkKind::door ? 4 : 0);
    }
    cursor.read_bytes(static_cast<std::size_t>(count) * width);
  }
  if (target.owner().empty() || target.local().value() == 0) throw schema::ScalarError("link target cannot be null");
  if (target.owner() == plugin.key) {
    const auto* local = find_record(plugin, target);
    const auto expected = Signature::from_string(kind == NaviLinkKind::door ? "REFR" : "NAVM");
    if (!local || local->header.signature != expected) throw schema::ScalarError("invalid local NAVI link target");
  }
  const auto raw = encode_plugin_form_id(target, plugin_form_id_context(plugin)).value();
  std::uint32_t old = 0;
  std::memcpy(&old, info->data.data() + at, 4);
  if (old == raw) return ScalarMutationStatus::unchanged;
  store(std::span{info->data}, at, raw);
  detail::mark_record_modified(plugin, *record);
  return ScalarMutationStatus::updated;
}

ScalarMutationStatus set_navmesh_edge_target(Plugin& plugin, const FormKey& key, std::size_t index,
                                           const FormKey& target) {
  return edit(plugin, key, 2, index, [&](auto data, auto) {
    if (target.owner().empty() || target.local().value() == 0) throw schema::ScalarError("edge target cannot be null");
    if (target.owner() == plugin.key) {
      const auto* record = find_record(plugin, target);
      if (!record || record->header.signature != Signature::from_string("NAVM"))
        throw schema::ScalarError("local edge target must be NAVM");
    }
    const auto raw = encode_plugin_form_id(target, plugin_form_id_context(plugin)).value();
    store(data, 4, raw);
  });
}

ScalarMutationStatus set_navmesh_vertex(Plugin& plugin, const FormKey& key, std::size_t index,
                                      const std::array<float, 3>& value) {
  return edit(plugin, key, 0, index, [&](auto data, auto) {
    for (std::size_t i = 0; i < value.size(); ++i) { finite(value[i]); store(data, i * 4, value[i]); }
  });
}

ScalarMutationStatus set_navmesh_triangle(Plugin& plugin, const FormKey& key, std::size_t index,
                                        const NavmeshTriangle& value) {
  return edit(plugin, key, 1, index, [&](auto data, auto counts) {
    finite(value.clearance);
    if (std::to_integer<std::uint8_t>(data[16]) != value.traversal) {
      throw schema::ScalarError("unknown triangle byte must be preserved");
    }
    std::uint32_t old_flags = 0;
    std::memcpy(&old_flags, data.data() + 17, 4);
    if (old_flags != value.flags) {
      throw schema::ScalarError("triangle and cover flags must be preserved");
    }
    for (std::size_t i = 0; i < 3; ++i) {
      std::uint16_t old_vertex = 0;
      std::int16_t old_edge = 0;
      std::memcpy(&old_vertex, data.data() + i * 2, sizeof old_vertex);
      std::memcpy(&old_edge, data.data() + 6 + i * 2, sizeof old_edge);
      if (value.vertices[i] != old_vertex && value.vertices[i] >= counts[0]) throw schema::ScalarError("triangle vertex is out of range");
      const auto limit = static_cast<std::int64_t>(((value.flags >> i) & 1) ? counts[2] : counts[1]);
      const auto low = ((value.flags >> i) & 1) ? 0 : -1;
      if (value.edges[i] != old_edge && (value.edges[i] < low || value.edges[i] >= limit)) throw schema::ScalarError("triangle edge is out of range");
      store(data, i * 2, value.vertices[i]); store(data, 6 + i * 2, value.edges[i]);
    }
    store(data, 12, value.clearance);
  });
}

ScalarMutationStatus set_navmesh_door(Plugin& plugin, const FormKey& key, std::size_t index,
                                    const NavmeshDoorLink& value) {
  return edit(plugin, key, 3, index, [&](auto data, auto counts) {
    if (value.triangle < 0 || value.triangle >= static_cast<std::int64_t>(counts[1])) throw schema::ScalarError("door triangle is out of range");
    if (value.door.owner().empty() || value.door.local().value() == 0) throw schema::ScalarError("door reference cannot be null");
    if (value.door.owner() == plugin.key) {
      const auto* target = find_record(plugin, value.door);
      if (!target || target->header.signature != Signature::from_string("REFR")) {
        throw schema::ScalarError("local door target must be REFR");
      }
    }
    const auto raw = encode_plugin_form_id(value.door, plugin_form_id_context(plugin)).value();
    store(data, 0, value.triangle); store(data, 2, value.crc); store(data, 6, raw);
  });
}

}
