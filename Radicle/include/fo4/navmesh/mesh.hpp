#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>
#include <string>
#include <vector>

namespace fo4::navmesh {

inline constexpr std::uint32_t k_flag_extra_edge_mask = 0x7u;
inline constexpr std::uint32_t k_flag_deleted = 0x8u;
inline constexpr std::uint32_t k_flag_overlapping = 0x20u;
inline constexpr std::uint32_t k_flag_preferred = 0x40u;
inline constexpr std::uint32_t k_flag_door = 0x400u;
inline constexpr std::uint32_t k_flag_visited = 0x800u;
inline constexpr std::uint32_t k_flag_cover_mask = 0x70000u;
inline constexpr std::uint32_t k_door_crc = 0xE48B73F3u;
inline constexpr std::size_t k_max_triangles = 32767;
inline constexpr std::size_t k_max_vertices = 65535;
inline constexpr float k_sink_depth = 30000.0f;

using Vertex = std::array<float, 3>;

struct Triangle {
  std::array<std::uint16_t, 3> v{};
  std::array<std::int16_t, 3> edge{-1, -1, -1};
  float clearance{0.0f};
  std::uint8_t traversal{0};
  std::uint32_t flags{k_flag_visited};
};

struct EdgeLink {
  std::uint32_t type{0};
  std::uint32_t navmesh{0};
  std::int16_t triangle{0};
  std::uint8_t edge{0};
};

struct DoorLink {
  std::int16_t triangle{0};
  std::uint32_t crc{k_door_crc};
  std::uint32_t door{0};
};

struct Cover {
  std::array<std::uint16_t, 2> v{};
  std::array<std::uint8_t, 4> data{16, 9, 0, 0};
};

struct CoverMapRow {
  std::uint16_t key{0};
  std::uint16_t cover{0};
};

using Waypoint = std::array<std::byte, 18>;

// Invariant: form ids stay raw, so a mesh round-trips without a master table.
struct Mesh {
  std::uint32_t version{15};
  std::uint32_t magic{0xA5E9A03Cu};
  std::uint32_t parent_world{0};
  std::uint32_t parent{0};
  std::vector<Vertex> vertices;
  std::vector<Triangle> triangles;
  std::vector<EdgeLink> links;
  std::vector<DoorLink> doors;
  std::vector<Cover> covers;
  std::vector<CoverMapRow> cover_map;
  std::vector<Waypoint> waypoints;
};

std::optional<Mesh> parse(std::span<const std::byte> data, std::string* error = nullptr);
std::vector<std::byte> serialize(const Mesh& mesh);

// Invariant: slot i of a triangle runs from vertex i to vertex (i+1)%3; an extra slot (flag bit i) is left alone.
void relink(Mesh& mesh);

bool same_topology(const Mesh& mesh, std::span<const Triangle> triangles);

// Requires every triangle index below the vertex count and the size caps; returns the reason when not.
std::optional<std::string> validate(std::span<const Vertex> vertices, std::span<const Triangle> triangles);

// Invariant: links, doors, covers and waypoints survive only when no triangle index changed.
void replace_geometry(Mesh& mesh, std::vector<Vertex> vertices, std::vector<Triangle> triangles);

// Invariant: the first cover of every chain carries byte 3 = 128 and its triangle edge carries the cover flag.
std::size_t find_cover(Mesh& mesh);

struct CoverEdit {
  std::uint32_t triangle{0};
  std::uint8_t edge{0};
  bool cover{true};
  std::optional<std::array<std::uint8_t, 4>> data;
};

struct CoverEditStats { std::size_t added{0}, removed{0}, updated{0}; };

// Requires each edit to name a boundary edge (no neighbour, no extra link) of an existing triangle; otherwise returns the reason and leaves the mesh unchanged.
// Invariant: bit 0x80 of data byte 3 marks the first cover of a chain; only the covers next to an edited edge are re-marked, the rest keep their bytes.
std::optional<std::string> edit_covers(Mesh& mesh, std::span<const CoverEdit> edits, CoverEditStats* stats = nullptr);

std::optional<std::size_t> cover_at(const Mesh& mesh, std::size_t triangle, std::size_t edge);

struct DoorSite {
  std::uint32_t door{0};
  Vertex centre{};
};
std::size_t link_doors(Mesh& mesh, std::span<const DoorSite> doors, float max_distance);

// Invariant: after this call no type 0 link (to target when given) remains, and the freed extra slots are boundary again.
void drop_portal_links(Mesh& mesh, std::optional<std::uint32_t> target = std::nullopt);
std::size_t link_borders(Mesh& mesh, std::uint32_t neighbour_id, const Mesh& neighbour, float tolerance);

void sink(Mesh& mesh);

enum class IssueKind : std::uint8_t {
  degenerate,
  inverted,
  bad_index,
  stale_edge,
  unlinked_edge,
  overlap,
  island,
};

struct Issue {
  IssueKind kind{IssueKind::degenerate};
  std::int32_t triangle{-1};
  std::int32_t edge{-1};
  std::uint32_t count{1};
};

std::vector<Issue> check(const Mesh& mesh);
const char* issue_code(IssueKind kind);

}  // namespace fo4::navmesh
