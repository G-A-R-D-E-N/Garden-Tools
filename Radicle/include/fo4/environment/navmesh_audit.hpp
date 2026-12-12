#pragma once

#include "fo4/environment/navmesh.hpp"

#include <cstddef>
#include <cstdint>
#include <span>
#include <vector>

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
