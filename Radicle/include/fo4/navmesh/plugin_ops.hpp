#pragma once

#include "fo4/archive/assets.hpp"
#include "fo4/environment/environment.hpp"
#include "fo4/navmesh/collect.hpp"
#include "fo4/navmesh/mesh.hpp"
#include "fo4/plugin_core/container.hpp"

#include <cstddef>
#include <span>
#include <stdexcept>
#include <string>
#include <vector>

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
