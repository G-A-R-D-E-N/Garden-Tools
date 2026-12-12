#include "fo4/navmesh/plugin_ops.hpp"

#include "fo4/environment/cell_view.hpp"
#include "fo4/forms/cell_edit.hpp"
#include "fo4/forms/cell_relocate_nav.hpp"
#include "fo4/plugin/navmesh_structure.hpp"
#include "fo4/plugin/maintenance.hpp"
#include "fo4/plugin_core/reader.hpp"
#include "fo4/plugin_core/record_edit.hpp"
#include "fo4/plugin_core/visit.hpp"
#include "fo4/schema/form_link_mixed.hpp"

#include <algorithm>
#include <optional>
#include <set>
#include <utility>

namespace fo4::navmesh {
namespace {

const Signature k_navm = Signature::from_string("NAVM");
const Signature k_nvnm = Signature::from_string("NVNM");
const Signature k_pnam = Signature::from_string("PNAM");
const Signature k_nnam = Signature::from_string("NNAM");
const Signature k_mnam = Signature::from_string("MNAM");

struct Lists { bool vertex_lists{false}, triangle_map{false}; };

Lists lists_of(const Record& record) {
  Lists out;
  for (const auto& sub : record.subrecords) {
    if (sub.signature == k_pnam || sub.signature == k_nnam) out.vertex_lists = out.vertex_lists || !sub.data.empty();
    if (sub.signature == k_mnam) out.triangle_map = out.triangle_map || !sub.data.empty();
  }
  return out;
}

void write_navi_entry(Plugin& plugin, const env::Environment& environment, const FormKey& key, const Mesh& mesh,
                      FinalizeStats& stats) {
  if (mesh.vertices.empty()) return;
  forms::NavmeshInfoInput input;
  input.navmesh = key;
  double sum[3] = {0.0, 0.0, 0.0};
  for (const auto& v : mesh.vertices) {
    for (std::size_t i = 0; i < 3; ++i) sum[i] += v[i];
  }
  for (std::size_t i = 0; i < 3; ++i) input.location[i] = static_cast<float>(sum[i] / static_cast<double>(mesh.vertices.size()));
  input.crc = mesh.magic;
  input.parent_world = mesh.parent_world;
  input.parent = mesh.parent;
  for (const auto& link : mesh.links) input.links.push_back(link.navmesh);
  for (const auto& door : mesh.doors) input.doors.emplace_back(door.crc, door.door);
  switch (forms::update_navmesh_info(plugin, environment, input)) {
    case forms::NavmeshInfoStatus::updated: ++stats.navi_entries; break;
    case forms::NavmeshInfoStatus::malformed: ++stats.navi_failed; break;
    case forms::NavmeshInfoStatus::unchanged:
    case forms::NavmeshInfoStatus::no_navi: break;
  }
}

const Subrecord& geometry_of(const Record& record) {
  const Subrecord* found = nullptr;
  for (const auto& sub : record.subrecords) {
    if (sub.signature != k_nvnm) continue;
    if (found != nullptr) throw NavmeshError("duplicate NVNM geometry");
    found = &sub;
  }
  if (found == nullptr) throw NavmeshError("navmesh has no NVNM geometry");
  return *found;
}

Mesh parse_record(const Record& record) {
  if (record.header.signature != k_navm) throw NavmeshError("record is not a NAVM");
  if (record.undecodable) throw NavmeshError("navmesh record is undecodable");
  std::string error;
  auto mesh = parse(geometry_of(record).data, &error);
  if (!mesh) throw NavmeshError("unsupported navmesh geometry: " + error);
  return std::move(*mesh);
}

Record* mutable_navm(Plugin& plugin, const FormKey& key) {
  auto* record = detail::find_mutable_record(plugin, key);
  if (record == nullptr) {
    assign_record_form_keys(plugin);
    record = detail::find_mutable_record(plugin, key);
  }
  if (record == nullptr) throw NavmeshError("navmesh is not in this plugin");
  if (record->header.signature != k_navm) throw NavmeshError("record is not a NAVM");
  return record;
}

std::uint32_t raw_id(const Plugin& plugin, const FormKey& key) {
  return encode_plugin_form_id(key, plugin_form_id_context(plugin)).value();
}

std::optional<std::uint32_t> try_raw_id(const Plugin& plugin, const FormKey& key) {
  try {
    return raw_id(plugin, key);
  } catch (const FormIdError&) {
    return std::nullopt;
  }
}

bool back_links_change(const Plugin& holder, const Mesh& neighbour, const FormKey& self, const Mesh& mesh) {
  const auto id = try_raw_id(holder, self);
  if (!id) return true;
  auto copy = neighbour;
  drop_portal_links(copy, *id);
  link_borders(copy, *id, mesh, k_border_tolerance);
  return serialize(copy) != serialize(neighbour);
}

bool links_to(const Mesh& mesh, std::optional<std::uint32_t> id) {
  return id && std::any_of(mesh.links.begin(), mesh.links.end(),
                           [&](const EdgeLink& link) { return link.type == 0 && link.navmesh == *id; });
}

}  // namespace

Mesh read_mesh(const Plugin& plugin, const FormKey& key) {
  const auto* record = find_record(plugin, key);
  if (record == nullptr) throw NavmeshError("navmesh is not in this plugin");
  std::optional<Record> scratch;
  return parse_record(transient_view(*record, scratch));
}

void write_mesh(Plugin& plugin, const FormKey& key, const Mesh& mesh) {
  if (const auto reason = validate(mesh.vertices, mesh.triangles)) throw NavmeshError(*reason);
  auto* record = mutable_navm(plugin, key);
  const auto old = parse_record(*record);
  const auto lists = lists_of(*record);
  if (lists.vertex_lists && old.vertices.size() != mesh.vertices.size()) {
    throw NavmeshError("this navmesh has vertex lists (PNAM/NNAM); the vertex count cannot change");
  }
  if (lists.triangle_map && old.triangles.size() != mesh.triangles.size()) {
    throw NavmeshError("this navmesh has a triangle map (MNAM); the triangle count cannot change");
  }
  auto* geometry = &*std::find_if(record->subrecords.begin(), record->subrecords.end(),
                                  [](const Subrecord& sub) { return sub.signature == k_nvnm; });
  if (record->header.form_version < 128 || !navmesh_mixed_formid_offsets(*record, *geometry)) {
    throw NavmeshError("unsupported navmesh geometry layout");
  }
  auto bytes = serialize(mesh);
  Subrecord probe = *geometry;
  probe.data = bytes;
  if (!navmesh_mixed_formid_offsets(*record, probe)) throw NavmeshError("navmesh edit would produce an invalid layout");
  geometry->data = std::move(bytes);
  detail::mark_record_modified(plugin, *record);
}

void set_geometry(Plugin& plugin, const FormKey& key, std::vector<Vertex> vertices, std::vector<Triangle> triangles) {
  auto mesh = read_mesh(plugin, key);
  replace_geometry(mesh, std::move(vertices), std::move(triangles));
  write_mesh(plugin, key, mesh);
}

GenerateStats generate_navmesh(Plugin& plugin, const env::Environment& environment,
                               const archive::AssetResolver& assets, const FormKey& cell, const FormKey& key,
                               const GenerateSettings& settings) {
  if (const auto reason = check_settings(settings)) throw NavmeshError(*reason);
  auto mesh = read_mesh(plugin, key);
  const auto soup = collect_cell_soup(environment, assets, cell);
  if (soup.triangles.empty()) throw NavmeshError("the cell has no collision geometry to build a navmesh from");
  auto generated = generate(soup.triangles, cell_bounds(soup), settings);
  if (generated.triangles.empty()) throw NavmeshError("no walkable surface found; check agent height, climb and slope");
  GenerateStats stats{soup.triangles.size(), soup.land_triangles, soup.models, soup.models_without_collision,
                      generated.vertices.size(), generated.triangles.size(), generated.cell_size};
  replace_geometry(mesh, std::move(generated.vertices), std::move(generated.triangles));
  write_mesh(plugin, key, mesh);
  return stats;
}

FinalizeStats finalize_navmesh(Plugin& plugin, const env::Environment& environment, const FormKey& cell,
                               const FormKey& key) {
  auto mesh = read_mesh(plugin, key);
  FinalizeStats stats;
  const auto listing = env::list_cell_references(environment, cell);
  std::vector<DoorSite> doors;
  static const Signature door = Signature::from_string("DOOR");
  for (const auto& ref : listing.references) {
    if (ref.initially_disabled || !ref.base_info || ref.base_info->signature != door) continue;
    try {
      doors.push_back({raw_id(plugin, ref.key), {ref.transform.x, ref.transform.y, ref.transform.z}});
    } catch (const FormIdError&) {
      ++stats.doors_skipped;
    }
  }
  stats.doors_linked = link_doors(mesh, doors, k_door_reach);
  drop_portal_links(mesh);
  const auto self_id = raw_id(plugin, key);
  const auto grid = listing.cell.grid;
  std::vector<FormKey> cells{cell};
  if (!listing.cell.interior && grid && listing.cell.worldspace) {
    for (int dy = -1; dy <= 1; ++dy) {
      for (int dx = -1; dx <= 1; ++dx) {
        if (dx == 0 && dy == 0) continue;
        const auto at = env::find_cell_at_grid(environment, *listing.cell.worldspace, grid->x + dx, grid->y + dy);
        if (at) cells.push_back(*at);
      }
    }
  }
  std::set<FormKey> seen{key};
  for (const auto& neighbour_cell : cells) {
    for (const auto& child : environment.cell_children(neighbour_cell)) {
      if (child.ref == nullptr || child.ref->record->header.signature != k_navm) continue;
      const auto nkey = child.ref->record->form_key;
      if (child.ref->record->header.flags.is_deleted() || !seen.insert(nkey).second) continue;
      const auto* local = find_record(plugin, nkey);
      const auto* winner = environment.winner(nkey);
      const Record* source = local != nullptr ? local : (winner != nullptr ? winner->record : nullptr);
      if (source == nullptr) continue;
      std::string error;
      auto probe = parse(geometry_of(*source).data, &error);
      if (!probe) continue;
      auto ours = mesh;
      const auto forward = link_borders(ours, 0, *probe, k_border_tolerance);
      auto theirs = *probe;
      const auto back = link_borders(theirs, 0, mesh, k_border_tolerance);
      const auto stale =
          links_to(*probe, local != nullptr ? std::optional{self_id} : try_raw_id(environment.plugin(winner->plugin), key));
      if (forward == 0 && back == 0 && !stale) continue;
      if (local == nullptr && !back_links_change(environment.plugin(winner->plugin), *probe, key, mesh)) {
        if (const auto their = try_raw_id(plugin, nkey)) {
          stats.border_links += link_borders(mesh, *their, *probe, k_border_tolerance);
          continue;
        }
      }
      if (!forms::ensure_navmesh_override(plugin, environment, nkey)) continue;
      const auto their_id = raw_id(plugin, nkey);
      auto neighbour = read_mesh(plugin, nkey);
      const auto before = serialize(neighbour);
      drop_portal_links(neighbour, self_id);
      stats.border_links += link_borders(mesh, their_id, neighbour, k_border_tolerance);
      link_borders(neighbour, self_id, mesh, k_border_tolerance);
      if (serialize(neighbour) != before) {
        write_mesh(plugin, nkey, neighbour);
        stats.neighbours.push_back(nkey);
        write_navi_entry(plugin, environment, nkey, neighbour, stats);
      }
    }
  }
  write_mesh(plugin, key, mesh);
  write_navi_entry(plugin, environment, key, mesh, stats);
  return stats;
}

std::vector<Issue> check_navmesh(const Plugin& plugin, const FormKey& key) { return check(read_mesh(plugin, key)); }

std::size_t find_cover_edges(Plugin& plugin, const FormKey& key) {
  auto mesh = read_mesh(plugin, key);
  const auto count = find_cover(mesh);
  write_mesh(plugin, key, mesh);
  return count;
}

CoverEditStats edit_cover_edges(Plugin& plugin, const FormKey& key, std::span<const CoverEdit> edits) {
  auto mesh = read_mesh(plugin, key);
  CoverEditStats stats;
  if (const auto error = edit_covers(mesh, edits, &stats)) throw NavmeshError(*error);
  write_mesh(plugin, key, mesh);
  return stats;
}

std::size_t drop_to_ground(Plugin& plugin, const env::Environment& environment, const archive::AssetResolver& assets,
                           const FormKey& cell, const FormKey& key, const std::vector<std::uint32_t>& indices,
                           float reach) {
  auto mesh = read_mesh(plugin, key);
  const auto soup = collect_cell_soup(environment, assets, cell);
  std::size_t moved = 0;
  for (const auto index : indices) {
    if (index >= mesh.vertices.size()) throw NavmeshError("vertex index out of range");
    auto& v = mesh.vertices[index];
    if (const auto z = ground_below(soup.triangles, v[0], v[1], v[2], reach)) {
      v[2] = *z;
      ++moved;
    }
  }
  if (moved != 0) write_mesh(plugin, key, mesh);
  return moved;
}

FormKey create_navmesh_in_cell(Plugin& plugin, const env::Environment& environment, const FormKey& cell) {
  assign_record_form_keys(plugin);
  const auto* winner = environment.winner(cell);
  if (winner == nullptr) throw NavmeshError("cell not found");
  const auto status = forms::copy_cell_as_override(plugin, environment.plugin(winner->plugin), cell);
  if (status != forms::CellOverrideStatus::inserted && status != forms::CellOverrideStatus::already_exists) {
    throw NavmeshError("the record is not a cell that can be overridden");
  }
  try {
    return create_navmesh(plugin, cell);
  } catch (const std::exception& error) {
    throw NavmeshError(error.what());
  }
}

bool owns_navmesh(const Plugin& plugin, const FormKey& key) { return key.owner() == plugin.key; }

void sink_navmesh(Plugin& plugin, const env::Environment& environment, const FormKey& key) {
  if (!forms::ensure_navmesh_override(plugin, environment, key)) throw NavmeshError("navmesh not found");
  auto mesh = read_mesh(plugin, key);
  sink(mesh);
  write_mesh(plugin, key, mesh);
}

void delete_navmesh(Plugin& plugin, const env::Environment& environment, const FormKey& key) {
  if (!owns_navmesh(plugin, key)) {
    throw NavmeshError("a navmesh from a master is never deleted; sink and disable it instead");
  }
  assign_record_form_keys(plugin);
  const auto self_id = raw_id(plugin, key);
  std::vector<FormKey> others;
  visit_records(std::as_const(plugin), [&](const Record& record) {
    if (record.header.signature == k_navm && record.form_key != key) others.push_back(record.form_key);
  });
  const std::vector<FormKey> keys{key};
  if (remove_records(plugin, keys) == 0) throw NavmeshError("navmesh is not in this plugin");
  forms::remove_navmesh_info(plugin, environment, key);
  FinalizeStats ignored;
  for (const auto& other : others) {
    Mesh mesh;
    try {
      mesh = read_mesh(plugin, other);
    } catch (const NavmeshError&) {
      continue;
    }
    const auto before = serialize(mesh);
    drop_portal_links(mesh, self_id);
    if (serialize(mesh) == before) continue;
    write_mesh(plugin, other, mesh);
    write_navi_entry(plugin, environment, other, mesh, ignored);
  }
}

}  // namespace fo4::navmesh
