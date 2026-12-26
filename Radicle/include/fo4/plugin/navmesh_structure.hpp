#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <optional>
#include <span>
#include <string>
#include <vector>

#include "fo4/core/formid.hpp"
#include "fo4/plugin/mutation.hpp"

namespace fo4 {

struct NavmeshTriangle {
  std::array<std::uint16_t, 3> vertices{};
  std::array<std::int16_t, 3> edges{};
  float clearance{0};
  std::uint8_t traversal{0};
  std::uint32_t flags{0};
  bool edge_is_extra(std::size_t i) const { return i < edges.size() && ((flags >> i) & 1u) != 0; }
};

struct NavmeshDoorLink {
  std::int16_t triangle{0};
  std::uint32_t crc{0};
  FormKey door;
};

struct NavmeshParent {
  std::uint32_t crc{0};
  FormKey world;
  FormKey cell;
  std::int16_t grid_y{0}, grid_x{0};
};

struct NavmeshEdgeLink {
  std::uint32_t type{0};
  FormKey navmesh;
  std::int16_t triangle{0};
  std::uint8_t edge{0};
};

struct NavmeshCover {
  std::array<std::uint16_t, 2> vertices{};
  std::array<std::uint8_t, 4> data{};
};

// Constraint: key is triangle * 4 + edge; cover indexes the cover table (stored in that byte order).
struct NavmeshCoverMap {
  std::uint16_t key{0};
  std::uint16_t cover{0};
};

struct NavmeshWaypoint {
  std::array<float, 3> position{};
  std::int16_t triangle{0};
  std::uint32_t flags{0};
};

struct NaviDoorLink {
  std::uint32_t crc{0};
  FormKey door;
};

struct NavmeshInfo {
  FormKey navmesh;
  std::uint32_t flags{0};
  std::array<float, 3> location{};
  float preferred{0};
  std::vector<FormKey> edges, preferred_edges;
  std::vector<NaviDoorLink> doors;
  bool has_island{false};
  std::span<const std::byte> island;
  NavmeshParent parent;
};

struct RawNvnmGrid {
  std::uint32_t divisor{0};
  float max_x_distance{0.0f};
  float max_y_distance{0.0f};
  std::array<float, 3> min{};
  std::array<float, 3> max{};
  std::vector<std::vector<std::uint16_t>> cells;
};

struct RawNvnmEdgeLink {
  std::uint32_t type{0};
  std::uint32_t navmesh_form_id{0};
  std::int16_t triangle{0};
  std::uint8_t edge{0};
};

struct RawNvnmGeometry {
  std::uint32_t version{0};
  std::uint32_t magic{0};
  std::uint32_t parent_world{0};
  std::uint32_t parent_cell{0};
  std::vector<std::array<float, 3>> vertices;
  std::vector<NavmeshTriangle> triangles;
  std::vector<RawNvnmEdgeLink> edge_links;
  std::size_t edge_link_count{0};
  std::size_t door_link_count{0};
  std::size_t cover_count{0};
  std::size_t cover_map_count{0};
  std::size_t waypoint_count{0};
  std::vector<NavmeshCover> covers;
  std::vector<NavmeshCoverMap> cover_map;
  RawNvnmGrid grid;
};

inline void read_cover_rows(std::span<const std::byte> data, std::size_t table_end, std::vector<NavmeshCover>& covers) {
  for (std::size_t i = 0; i < covers.size(); ++i) {
    const auto* row = data.data() + table_end - (covers.size() - i) * 8u;
    std::memcpy(covers[i].vertices.data(), row, 4);
    std::memcpy(covers[i].data.data(), row + 4, 4);
  }
}

inline void read_cover_map_rows(std::span<const std::byte> data, std::size_t table_end,
                                std::vector<NavmeshCoverMap>& cover_map) {
  for (std::size_t i = 0; i < cover_map.size(); ++i) {
    const auto* row = data.data() + table_end - (cover_map.size() - i) * 4u;
    std::memcpy(&cover_map[i].key, row, 2);
    std::memcpy(&cover_map[i].cover, row + 2, 2);
  }
}

inline std::optional<RawNvnmGeometry> parse_raw_nvnm(std::span<const std::byte> data,
                                                     std::string* error_out = nullptr) {
  const auto fail = [error_out](std::string message) -> std::optional<RawNvnmGeometry> {
    if (error_out != nullptr) *error_out = std::move(message);
    return std::nullopt;
  };
  std::size_t cursor = 0;
  const auto read_raw = [&](void* dst, std::size_t bytes) -> bool {
    if (cursor > data.size() || data.size() - cursor < bytes) return false;
    if (bytes != 0) std::memcpy(dst, data.data() + cursor, bytes);
    cursor += bytes;
    return true;
  };
  const auto read_u8 = [&](std::uint8_t& out) { return read_raw(&out, sizeof(out)); };
  const auto read_u16 = [&](std::uint16_t& out) { return read_raw(&out, sizeof(out)); };
  const auto read_i16 = [&](std::int16_t& out) { return read_raw(&out, sizeof(out)); };
  const auto read_u32 = [&](std::uint32_t& out) { return read_raw(&out, sizeof(out)); };
  const auto read_f32 = [&](float& out) { return read_raw(&out, sizeof(out)); };

  RawNvnmGeometry out;
  if (!read_u32(out.version) || !read_u32(out.magic) || !read_u32(out.parent_world) || !read_u32(out.parent_cell)) {
    return fail("truncated NVNM header");
  }
  if (out.version != 15u) {
    return fail("unsupported NVNM version " + std::to_string(out.version) + " (expected 15)");
  }

  std::uint32_t vertex_count = 0;
  if (!read_u32(vertex_count) || vertex_count > (data.size() - cursor) / 12u) {
    return fail("truncated NVNM vertex table");
  }
  out.vertices.resize(vertex_count);
  for (auto& v : out.vertices) {
    if (!read_f32(v[0]) || !read_f32(v[1]) || !read_f32(v[2])) return fail("truncated NVNM vertex table");
  }

  std::uint32_t triangle_count = 0;
  if (!read_u32(triangle_count) || triangle_count > (data.size() - cursor) / 21u) {
    return fail("truncated NVNM triangle table (each triangle must be 21 bytes)");
  }
  out.triangles.resize(triangle_count);
  for (auto& t : out.triangles) {
    for (auto& v : t.vertices) {
      if (!read_u16(v)) return fail("truncated NVNM triangle table");
    }
    for (auto& e : t.edges) {
      if (!read_i16(e)) return fail("truncated NVNM triangle table");
    }
    if (!read_f32(t.clearance) || !read_u8(t.traversal) || !read_u32(t.flags)) {
      return fail("truncated NVNM triangle table");
    }
  }

  std::uint32_t edge_link_count = 0;
  if (!read_u32(edge_link_count) || edge_link_count > (data.size() - cursor) / 11u) {
    return fail("truncated NVNM edge link table");
  }
  out.edge_links.resize(edge_link_count);
  for (auto& edge_link : out.edge_links) {
    if (!read_u32(edge_link.type) || !read_u32(edge_link.navmesh_form_id) ||
        !read_i16(edge_link.triangle) || !read_u8(edge_link.edge)) {
      return fail("truncated NVNM edge link table");
    }
  }
  out.edge_link_count = out.edge_links.size();

  const auto skip_block = [&](std::size_t stride, std::size_t& count_out, const char* label) -> bool {
    std::uint32_t count = 0;
    if (!read_u32(count) || count > (data.size() - cursor) / stride) {
      if (error_out != nullptr) *error_out = std::string("truncated NVNM ") + label;
      return false;
    }
    cursor += static_cast<std::size_t>(count) * stride;
    count_out = count;
    return true;
  };
  if (!skip_block(10u, out.door_link_count, "door link table")) return std::nullopt;
  if (!skip_block(8u, out.cover_count, "cover table")) return std::nullopt;
  out.covers.resize(out.cover_count);
  read_cover_rows(data, cursor, out.covers);
  if (!skip_block(4u, out.cover_map_count, "cover map table")) return std::nullopt;
  out.cover_map.resize(out.cover_map_count);
  read_cover_map_rows(data, cursor, out.cover_map);
  if (!skip_block(18u, out.waypoint_count, "waypoint table")) return std::nullopt;

  if (!read_u32(out.grid.divisor) || !read_f32(out.grid.max_x_distance) || !read_f32(out.grid.max_y_distance)) {
    return fail("truncated NVNM grid header");
  }
  for (auto& v : out.grid.min) {
    if (!read_f32(v)) return fail("truncated NVNM grid header");
  }
  for (auto& v : out.grid.max) {
    if (!read_f32(v)) return fail("truncated NVNM grid header");
  }
  if (out.grid.divisor > 4096u) {
    return fail("NVNM grid divisor " + std::to_string(out.grid.divisor) + " is out of range");
  }
  const std::size_t cell_count = static_cast<std::size_t>(out.grid.divisor) * out.grid.divisor;
  if (cell_count > (data.size() - cursor) / 4u) {
    return fail("truncated NVNM grid cells");
  }
  out.grid.cells.resize(cell_count);
  for (auto& cell : out.grid.cells) {
    std::uint32_t count = 0;
    if (!read_u32(count) || count > (data.size() - cursor) / 2u) return fail("truncated NVNM grid cells");
    cell.resize(count);
    for (auto& index : cell) {
      if (!read_u16(index)) return fail("truncated NVNM grid cells");
    }
  }
  if (cursor != data.size()) {
    return fail("NVNM has " + std::to_string(data.size() - cursor) + " trailing byte(s)");
  }
  return out;
}

}

namespace fo4 {

enum class NaviLinkKind { edge, preferred_edge, door };
ScalarMutationStatus set_navi_path_link(Plugin& plugin, const FormKey& key, std::size_t path,
                                        std::size_t index, const FormKey& target);
ScalarMutationStatus set_navi_link(Plugin& plugin, const FormKey& key, std::size_t info_index,
                                   NaviLinkKind kind, std::size_t index, const FormKey& target);

ScalarMutationStatus set_navmesh_edge_target(Plugin& plugin, const FormKey& key, std::size_t index,
                                           const FormKey& target);

ScalarMutationStatus set_navmesh_vertex(Plugin& plugin, const FormKey& key, std::size_t index,
                                      const std::array<float, 3>& value);
ScalarMutationStatus set_navmesh_triangle(Plugin& plugin, const FormKey& key, std::size_t index,
                                        const NavmeshTriangle& value);
ScalarMutationStatus set_navmesh_door(Plugin& plugin, const FormKey& key, std::size_t index,
                                    const NavmeshDoorLink& value);

}

namespace fo4 {

ScalarMutationStatus add_navmesh_vertex(Plugin& plugin, const FormKey& key, const std::array<float, 3>& value);
ScalarMutationStatus remove_navmesh_vertex(Plugin& plugin, const FormKey& key, std::size_t index);

ScalarMutationStatus add_navmesh_triangle(Plugin& plugin, const FormKey& key, const NavmeshTriangle& value);
ScalarMutationStatus remove_navmesh_triangle(Plugin& plugin, const FormKey& key, std::size_t index);

ScalarMutationStatus add_navmesh_edge_link(Plugin& plugin, const FormKey& key, const NavmeshEdgeLink& value);
ScalarMutationStatus remove_navmesh_edge_link(Plugin& plugin, const FormKey& key, std::size_t index);
ScalarMutationStatus attach_navmesh_edge_link(Plugin& plugin, const FormKey& key, std::size_t link,
                                              std::size_t triangle, std::size_t edge);

ScalarMutationStatus add_navmesh_door(Plugin& plugin, const FormKey& key, const NavmeshDoorLink& value);
ScalarMutationStatus remove_navmesh_door(Plugin& plugin, const FormKey& key, std::size_t index);

ScalarMutationStatus add_navmesh_cover(Plugin& plugin, const FormKey& key, const NavmeshCover& value);
ScalarMutationStatus remove_navmesh_cover(Plugin& plugin, const FormKey& key, std::size_t index);

ScalarMutationStatus add_navmesh_cover_map(Plugin& plugin, const FormKey& key, const NavmeshCoverMap& value);
ScalarMutationStatus remove_navmesh_cover_map(Plugin& plugin, const FormKey& key, std::size_t index);

ScalarMutationStatus add_navmesh_waypoint(Plugin& plugin, const FormKey& key, const NavmeshWaypoint& value);
ScalarMutationStatus remove_navmesh_waypoint(Plugin& plugin, const FormKey& key, std::size_t index);

ScalarMutationStatus add_navi_info(Plugin& plugin, const FormKey& key, const NavmeshInfo& value);
ScalarMutationStatus remove_navi_info(Plugin& plugin, const FormKey& key, std::size_t info_index);

ScalarMutationStatus add_navi_link(Plugin& plugin, const FormKey& key, std::size_t info_index,
                                   NaviLinkKind kind, const FormKey& navmesh);
ScalarMutationStatus add_navi_door(Plugin& plugin, const FormKey& key, std::size_t info_index,
                                   const NaviDoorLink& door);
ScalarMutationStatus remove_navi_link(Plugin& plugin, const FormKey& key, std::size_t info_index,
                                      NaviLinkKind kind, std::size_t index);

ScalarMutationStatus add_navi_deleted(Plugin& plugin, const FormKey& key, const FormKey& navmesh);
ScalarMutationStatus remove_navi_deleted(Plugin& plugin, const FormKey& key, std::size_t index);

ScalarMutationStatus add_navi_path(Plugin& plugin, const FormKey& key, const std::vector<FormKey>& links);
ScalarMutationStatus remove_navi_path(Plugin& plugin, const FormKey& key, std::size_t path);

FormKey create_navmesh(Plugin& plugin, const FormKey& cell);

}
