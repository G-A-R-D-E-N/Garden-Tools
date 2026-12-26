#pragma once

#include "fo4/archive/assets.hpp"
#include "fo4/environment/environment.hpp"
#include "fo4/plugin_core/container.hpp"

#include <array>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

// --- mesh.hpp ---
namespace fo4::navmesh {

inline constexpr std::uint32_t k_flag_extra_edge_mask = 0x7u;
inline constexpr std::uint32_t k_flag_deleted = 0x8u;
inline constexpr std::uint32_t k_flag_overlapping = 0x20u;
inline constexpr std::uint32_t k_flag_preferred = 0x40u;
inline constexpr std::uint32_t k_flag_water = 0x200u;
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

// Constraint: at most k_max_overlap_issues overlap issues are recorded; a mesh that reaches the limit is truncated.
inline constexpr std::size_t k_max_overlap_issues = 1000;
std::vector<Issue> check(const Mesh& mesh);
const char* issue_code(IssueKind kind);

}  // namespace fo4::navmesh

// --- generate.hpp ---
namespace fo4::navmesh {

struct GenerateSettings {
  float cell_size{48.0f};
  float agent_height{128.0f};
  float agent_radius{35.0f};
  float max_climb{24.0f};
  float max_slope_degrees{45.0f};
};

struct SoupTriangle {
  std::array<Vertex, 3> p{};
};

struct Bounds {
  Vertex min{};
  Vertex max{};
};

struct Generated {
  std::vector<Vertex> vertices;
  std::vector<Triangle> triangles;
  float cell_size{0.0f};
};

std::optional<std::string> check_settings(const GenerateSettings& settings);
Bounds bounds_of(std::span<const SoupTriangle> soup);

// Invariant: every triangle is counter-clockwise seen from +Z and carries the Visited flag.
Generated generate(std::span<const SoupTriangle> soup, const Bounds& bounds, const GenerateSettings& settings);

}  // namespace fo4::navmesh

// --- collect.hpp ---
namespace fo4::navmesh {

struct CellSoup {
  std::vector<SoupTriangle> triangles;
  bool interior{false};
  std::optional<std::pair<std::int32_t, std::int32_t>> grid;
  std::size_t models{0};
  std::size_t models_without_collision{0};
  std::size_t land_triangles{0};
};

// Constraint: needs the cell's own references and LAND from the environment and collision from the asset resolver.
CellSoup collect_cell_soup(const env::Environment& environment, const archive::AssetResolver& assets,
                           const FormKey& cell);

// Invariant: an exterior cell is its 4096 unit square, an interior cell is the soup's own bounds.
Bounds cell_bounds(const CellSoup& soup);

// Constraint: places one model triangle soup (NIF frame, game units) with a reference placement; used by tests.
std::vector<SoupTriangle> place_soup(std::span<const SoupTriangle> model, const std::array<float, 3>& position,
                                     const std::array<float, 3>& rotation, float scale);

// Invariant: the nearest walkable surface at or below z + reach under (x, y), nullopt when none.
std::optional<float> ground_below(std::span<const SoupTriangle> soup, float x, float y, float z, float reach);

}  // namespace fo4::navmesh

// --- plugin_ops.hpp ---
namespace fo4::navmesh {

class NavmeshError : public std::runtime_error {
public:
  using std::runtime_error::runtime_error;
};

inline constexpr float k_door_reach = 200.0f;
inline constexpr float k_border_tolerance = 16.0f;

// Constraint: all functions throw NavmeshError; a failed call leaves the plugin untouched.
Mesh read_mesh(const Plugin& plugin, const FormKey& key);

// Requires the vertex count to stay when PNAM/NNAM exist and the triangle count to stay when MNAM exists.
void write_mesh(Plugin& plugin, const FormKey& key, const Mesh& mesh);

void set_geometry(Plugin& plugin, const FormKey& key, std::vector<Vertex> vertices, std::vector<Triangle> triangles);

struct GenerateStats {
  std::size_t soup_triangles{0};
  std::size_t land_triangles{0};
  std::size_t models{0};
  std::size_t models_without_collision{0};
  std::size_t vertices{0};
  std::size_t triangles{0};
  float cell_size{0.0f};
};

GenerateStats generate_navmesh(Plugin& plugin, const env::Environment& environment,
                               const archive::AssetResolver& assets, const FormKey& cell, const FormKey& key,
                               const GenerateSettings& settings);

struct FinalizeStats {
  std::size_t doors_linked{0};
  std::size_t doors_skipped{0};
  std::size_t border_links{0};
  std::vector<FormKey> neighbours;
  std::size_t navi_entries{0};
  std::size_t navi_failed{0};
};

// Invariant: portal links are rebuilt from the neighbouring cells' navmeshes; a neighbour is overridden only when it gains a link.
// Constraint: every navmesh written here also gets its NAVI NVMI entry; navi_failed counts entries that could not be written.
FinalizeStats finalize_navmesh(Plugin& plugin, const env::Environment& environment, const FormKey& cell,
                               const FormKey& key);

std::vector<Issue> check_navmesh(const Plugin& plugin, const FormKey& key);

std::size_t find_cover_edges(Plugin& plugin, const FormKey& key);

// Requires every edit to name a boundary edge of the navmesh; a refused batch changes nothing.
CoverEditStats edit_cover_edges(Plugin& plugin, const FormKey& key, std::span<const CoverEdit> edits);

// Requires the soup of the cell; moves every listed vertex to the surface at or below it (reach units above).
std::size_t drop_to_ground(Plugin& plugin, const env::Environment& environment, const archive::AssetResolver& assets,
                           const FormKey& cell, const FormKey& key, const std::vector<std::uint32_t>& indices,
                           float reach);

// Constraint: a navmesh owned by another plugin is never deleted; it is overridden, sunk and flagged deleted instead.
// Requires the cell to exist in the environment; overrides it into the plugin when needed and adds an empty NAVM.
FormKey create_navmesh_in_cell(Plugin& plugin, const env::Environment& environment, const FormKey& cell);

bool owns_navmesh(const Plugin& plugin, const FormKey& key);
void sink_navmesh(Plugin& plugin, const env::Environment& environment, const FormKey& key);
void delete_navmesh(Plugin& plugin, const env::Environment& environment, const FormKey& key);

}  // namespace fo4::navmesh
