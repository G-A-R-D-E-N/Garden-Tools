#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>
#include <utility>
#include <vector>

#include "fo4/environment/environment.hpp"
#include "fo4/environment/navmesh.hpp"
#include "fo4/environment/placed.hpp"

namespace fo4::env {

enum class NavmeshAuditKind : std::uint8_t { broken_link, open_border_edge, island };

struct NavmeshAuditMesh {
  FormKey key;
  NavmeshGeometry geometry;
};

struct NavmeshAuditFinding {
  NavmeshAuditKind kind{NavmeshAuditKind::broken_link};
  FormKey navmesh;
  std::uint32_t triangle{0};
  std::uint8_t edge{0};
  FormKey target;
  std::size_t size{0};
};

struct NavmeshAuditResult {
  std::size_t navmeshes{0};
  std::size_t triangles{0};
  std::size_t skipped_triangles{0};
  std::size_t components{0};
  std::size_t outer_edges{0};
  std::vector<NavmeshAuditFinding> findings;
  std::vector<FormKey> unreadable;
};

inline constexpr float k_audit_border_tolerance = 1.0f;

NavmeshAuditResult audit_navmesh_set(std::span<const NavmeshAuditMesh> meshes);

NavmeshAuditResult audit_cell_navmeshes(const Environment& env, const FormKey& cell);
NavmeshAuditResult audit_worldspace_navmeshes(const Environment& env, const FormKey& world);

}  // namespace fo4::env

namespace fo4::env {

enum class PathVerdict : std::uint8_t { unknown, passable, needs_opening, blocked };

struct DoorState {
  bool locked{false};
  bool npc_has_key{false};
};

inline constexpr std::uint8_t k_lock_requires_key = 255;

PathVerdict door_verdict(const std::optional<LockData>& lock, const DoorState& state);

PathVerdict edge_link_verdict(std::uint32_t link_type);

struct TeleportLeg {
  FormKey destination_door;
  FormKey destination_cell;
  std::optional<FormKey> navmesh;
  std::int16_t triangle{-1};
  std::optional<std::array<float, 3>> approach;
  PathVerdict verdict{PathVerdict::unknown};
};

std::optional<TeleportLeg> teleport_leg(const Environment& env, const RecordRef& load_door,
                                        const DoorState& destination_state);

}  // namespace fo4::env

namespace fo4::env {

struct NavmeshPathOptions {
  std::uint32_t forbidden_class{0};
  bool allow_unknown_links{false};
  bool allow_unknown_doors{false};
  std::vector<std::pair<FormKey, DoorState>> door_states;
};

struct NavmeshPathNode {
  FormKey navmesh;
  std::uint32_t triangle{0};
  bool via_link{false};
  bool needs_opening{false};
};

enum class NavmeshPathStatus : std::uint8_t { found, no_path, invalid_endpoint };

struct NavmeshPath {
  NavmeshPathStatus status{NavmeshPathStatus::no_path};
  std::vector<NavmeshPathNode> nodes;
  float cost{0.0f};
};

NavmeshPath find_navmesh_path(const Environment& env, const FormKey& start_navmesh, std::uint32_t start_triangle,
                              const FormKey& goal_navmesh, std::uint32_t goal_triangle,
                              const NavmeshPathOptions& options);

}  // namespace fo4::env

namespace fo4::env {

inline constexpr float k_walk_metres_per_unit = 0.0142875f;
inline constexpr std::uint32_t k_walk_class_large_forbidden = 0x1u;
inline constexpr std::uint32_t k_race_flags2_large_pathing = 0x800u;
inline constexpr float k_walk_default_radius_units = 35.0f;
inline constexpr float k_walk_default_height_units = 128.0f;

struct WalkLink {
  std::array<float, 3> start{};
  std::array<float, 3> end{};
  std::uint32_t source_triangle{0};
  std::uint8_t source_edge{0};
  FormKey target_navmesh;
  std::uint32_t target_triangle{0};
  std::uint8_t target_edge{0};
  PathVerdict verdict{PathVerdict::unknown};
};

struct WalkDoor {
  FormKey door;
  std::vector<std::uint32_t> triangles;
};

struct WalkView {
  FormKey navmesh;
  bool has_grid{false};
  std::int16_t grid_x{0};
  std::int16_t grid_y{0};
  std::vector<std::array<float, 3>> vertices;
  std::vector<std::array<std::uint32_t, 3>> triangles;
  std::vector<std::uint32_t> triangle_class;
  std::size_t skipped_triangles{0};
  std::vector<WalkLink> links;
  std::vector<WalkDoor> doors;
};

struct AgentProfile {
  float radius{0.0f};
  float height{0.0f};
  bool large{false};
  std::uint32_t forbidden_class{0};
};

std::optional<WalkView> build_walk_view(const Environment& env, const RecordRef& navmesh, float inset_metres);

std::optional<AgentProfile> agent_profile(const Environment& env, const std::optional<FormKey>& race);

}  // namespace fo4::env
