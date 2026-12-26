#include "fo4/lod/object_tile.hpp"

#include "fo4/core/constants.hpp"
#include "fo4/lod/land_height.hpp"
#include "fo4/lod/mesh_geometry.hpp"
#include "fo4/lod/object_atlas.hpp"
#include "fo4/lod/parallel.hpp"
#include "fo4/material/material_file.hpp"
#include "fo4/nif/nif.hpp"
#include "object_tile_group.hpp"

#include <algorithm>
#include <array>
#include <cctype>
#include <cmath>
#include <limits>
#include <map>
#include <set>
#include <thread>
#include <utility>

namespace fo4::lod {
namespace {

using namespace tile_group;

std::string lower_copy(std::string_view text) {
  std::string out{text};
  for (auto& ch : out) ch = static_cast<char>(std::tolower(static_cast<unsigned char>(ch)));
  return out;
}

std::int32_t floor_div(std::int32_t value, std::int32_t divisor) {
  const auto quotient = value / divisor;
  return (value % divisor != 0 && value < 0) ? quotient - 1 : quotient;
}

bool finite_vertex(const ObjectTileVertex& vertex) {
  return std::isfinite(vertex.x) && std::isfinite(vertex.y) && std::isfinite(vertex.z) &&
         std::isfinite(vertex.u) && std::isfinite(vertex.v) && std::isfinite(vertex.nx) &&
         std::isfinite(vertex.ny) && std::isfinite(vertex.nz);
}

std::array<float, 3> engine_rotate(const float* basis, float x, float y, float z) {
  return {(y * basis[1] + x * basis[0]) + z * basis[2], (x * basis[3] + y * basis[4]) + z * basis[5],
          (x * basis[6] + y * basis[7]) + z * basis[8]};
}

struct CornerTransform {
  fo4::nif::Transform global;
  std::array<float, 9> rotation{};
  float scale{1.0f};
  float origin_x{0.0f};
  float origin_y{0.0f};
  float level_scale{1.0f};
  UvWindow window;
  const LodObjectCandidate* candidate{nullptr};
  const ObjectAppendContext* ctx{nullptr};
};

std::array<float, 3> rotate_unit_channel(const std::vector<float>& channel, std::size_t source,
                                         const CornerTransform& xform) {
  const auto decoded = [](float value) {
    const float byte = std::round((value + 1.0f) * 127.5f);
    const float exact = byte * (1.0f / 127.5f) - 1.0f;
    return std::fabs(exact - value) < 1e-6f ? exact : value;
  };
  const float cx = decoded(channel[source * 3]);
  const float cy = decoded(channel[source * 3 + 1]);
  const float cz = decoded(channel[source * 3 + 2]);
  const auto moved = engine_rotate(xform.global.r, cx, cy, cz);
  auto out = engine_rotate(xform.rotation.data(), moved[0], moved[1], moved[2]);
  const float length = std::sqrt((out[0] * out[0] + out[1] * out[1]) + out[2] * out[2]);
  if (length <= 1e-6f) return {0.0f, 0.0f, 0.0f};
  const float inverse = 1.0f / length;
  return {out[0] * inverse, out[1] * inverse, out[2] * inverse};
}

bool finite_vec3(const std::array<float, 3>& value) {
  return std::isfinite(value[0]) && std::isfinite(value[1]) && std::isfinite(value[2]);
}

void apply_vertex_frame(const fo4::nif::Shape& shape, std::size_t source, const CornerTransform& xform,
                        ObjectTileVertex& vertex) {
  if (shape.normals.size() < (source + 1) * 3) return;
  const auto normal = rotate_unit_channel(shape.normals, source, xform);
  vertex.nx = normal[0];
  vertex.ny = normal[1];
  vertex.nz = normal[2];
  if (shape.tangents.size() < (source + 1) * 3 || shape.bitangents.size() < (source + 1) * 3) return;
  const auto tangent = rotate_unit_channel(shape.tangents, source, xform);
  const auto bitangent = rotate_unit_channel(shape.bitangents, source, xform);
  if (!finite_vec3(tangent) || !finite_vec3(bitangent)) return;
  vertex.tx = tangent[0];
  vertex.ty = tangent[1];
  vertex.tz = tangent[2];
  vertex.bx = bitangent[0];
  vertex.by = bitangent[1];
  vertex.bz = bitangent[2];
  vertex.frame = true;
}

bool build_object_corner(const fo4::nif::Shape& shape, std::size_t source, const CornerTransform& xform,
                         std::vector<std::int8_t>& below, ObjectTileVertex& vertex, bool& under) {
  const auto& candidate = *xform.candidate;
  const auto& ctx = *xform.ctx;
  const auto moved = engine_rotate(xform.global.r, shape.verts[source * 3], shape.verts[source * 3 + 1],
                                   shape.verts[source * 3 + 2]);
  const float gx = xform.global.t[0] + xform.global.s * moved[0];
  const float gy = xform.global.t[1] + xform.global.s * moved[1];
  const float gz = xform.global.t[2] + xform.global.s * moved[2];
  const auto placed_offset = engine_rotate(xform.rotation.data(), gx, gy, gz);
  const float offset_x = xform.scale * placed_offset[0];
  const float offset_y = xform.scale * placed_offset[1];
  const float offset_z = xform.scale * placed_offset[2];
  const float world_x = candidate.position[0] + offset_x;
  const float world_y = candidate.position[1] + offset_y;
  const float world_z = candidate.position[2] + offset_z;
  vertex.x = ((candidate.position[0] - xform.origin_x) + offset_x) / xform.level_scale;
  vertex.y = ((candidate.position[1] - xform.origin_y) + offset_y) / xform.level_scale;
  vertex.z = world_z / xform.level_scale;
  if (ctx.terrain != nullptr) {
    auto& known = below[source];
    if (known < 0) {
      const auto ground = land_height_at(*ctx.terrain, world_x, world_y);
      const bool lower = ground.has_value() && static_cast<double>(world_z) < *ground - k_object_cull_depth;
      known = lower ? std::int8_t{1} : std::int8_t{0};
    }
    under = known == 1;
  }
  if (shape.uvs.size() >= (source + 1) * 2) {
    vertex.u =
        std::clamp(shape.uvs[source * 2] - xform.window.origin[0], 0.0f, static_cast<float>(xform.window.repeat[0]));
    vertex.v =
        std::clamp(shape.uvs[source * 2 + 1] - xform.window.origin[1], 0.0f, static_cast<float>(xform.window.repeat[1]));
  }
  if (!ctx.options.no_vertex_colors && shape.colors.size() >= (source + 1) * 4) {
    for (std::size_t part = 0; part < 4; ++part) {
      const float value = shape.colors[source * 4 + part];
      vertex.color[part] = static_cast<std::uint8_t>(std::floor(std::clamp(value, 0.0f, 1.0f) * 255.0f + 0.5f));
    }
  }
  apply_vertex_frame(shape, source, xform, vertex);
  return finite_vertex(vertex);
}

void compute_triangle_tangents(std::array<ObjectTileVertex, 3>& corners) {
  const float du1 = corners[1].u - corners[0].u;
  const float dv1 = corners[1].v - corners[0].v;
  const float du2 = corners[2].u - corners[0].u;
  const float dv2 = corners[2].v - corners[0].v;
  const float determinant = du1 * dv2 - du2 * dv1;
  std::array<float, 3> tangent{1.0f, 0.0f, 0.0f};
  if (std::fabs(determinant) > 1e-12f) {
    const float inverse = 1.0f / determinant;
    const float ex = corners[1].x - corners[0].x;
    const float ey = corners[1].y - corners[0].y;
    const float ez = corners[1].z - corners[0].z;
    const float fx = corners[2].x - corners[0].x;
    const float fy = corners[2].y - corners[0].y;
    const float fz = corners[2].z - corners[0].z;
    tangent = {(ex * dv2 - fx * dv1) * inverse, (ey * dv2 - fy * dv1) * inverse, (ez * dv2 - fz * dv1) * inverse};
  }
  for (auto& corner : corners) {
    if (corner.frame) continue;
    float tx = tangent[0];
    float ty = tangent[1];
    float tz = tangent[2];
    const float along = tx * corner.nx + ty * corner.ny + tz * corner.nz;
    tx -= corner.nx * along;
    ty -= corner.ny * along;
    tz -= corner.nz * along;
    float length = std::sqrt(tx * tx + ty * ty + tz * tz);
    if (!(length > 0.0f)) {
      const float helper_x = std::fabs(corner.nz) < 0.9f ? 0.0f : 1.0f;
      const float helper_z = std::fabs(corner.nz) < 0.9f ? 1.0f : 0.0f;
      tx = -helper_z * corner.ny;
      ty = helper_z * corner.nx - helper_x * corner.nz;
      tz = helper_x * corner.ny;
      length = std::sqrt(tx * tx + ty * ty + tz * tz);
    }
    if (length > 0.0f) {
      tx /= length;
      ty /= length;
      tz /= length;
    }
    corner.tx = tx;
    corner.ty = ty;
    corner.tz = tz;
  }
}

struct EmitTriangleState {
  std::size_t group{0};
  std::size_t marked_group{std::numeric_limits<std::size_t>::max()};
  std::vector<std::int32_t> placed;
};

void emit_object_triangle(ObjectTile& tile, const TileGroupKey& surface, const UvWindow& window,
                          const LodObjectCandidate& candidate, const std::array<ObjectTileVertex, 3>& corners,
                          const std::array<std::size_t, 3>& sources, EmitTriangleState& state) {
  bool group_missing = state.group == tile.shapes.size();
  std::size_t needed = 0;
  for (std::size_t corner = 0; corner < 3; ++corner) {
    if (state.placed[sources[corner]] >= 0) continue;
    bool repeated = false;
    for (std::size_t earlier = 0; earlier < corner; ++earlier) {
      repeated = repeated || sources[earlier] == sources[corner];
    }
    if (!repeated) ++needed;
  }
  if (!group_missing && tile.shapes[state.group].vertices.size() + needed > k_max_vertices) {
    group_missing = true;
    std::fill(state.placed.begin(), state.placed.end(), -1);
  }
  if (group_missing) {
    ObjectTileShape created;
    created.name = surface.alpha ? "obj-at" : "obj";
    created.toggle_ref = surface.toggle_ref;
    created.material = surface.material;
    created.textures = surface.textures;
    created.uv_repeat = window.repeat;
    created.alpha_threshold = surface.alpha_threshold;
    created.backlight_power = surface.backlight_power;
    tile.shapes.push_back(std::move(created));
    state.group = tile.shapes.size() - 1;
  }
  auto& target = tile.shapes[state.group];
  target.uv_clamped = target.uv_clamped || window.clamped;
  if (state.marked_group != state.group) {
    target.block_starts.emplace_back(static_cast<std::uint32_t>(target.vertices.size()),
                                     static_cast<std::uint32_t>(target.triangles.size()));
    target.block_serials.push_back(tile.block_serial++);
    state.marked_group = state.group;
  }
  for (std::size_t corner = 0; corner < 3; ++corner) {
    auto& slot = state.placed[sources[corner]];
    if (slot < 0) {
      slot = static_cast<std::int32_t>(target.vertices.size());
      target.vertices.push_back(corners[corner]);
    }
    target.triangles.push_back(static_cast<std::uint16_t>(slot));
  }
  if (tile.level == 4) {
    const auto cell_column = candidate.cell_x - tile.origin_cell_x;
    const auto cell_row = candidate.cell_y - tile.origin_cell_y;
    const bool inside = cell_column >= 0 && cell_column < tile.level && cell_row >= 0 && cell_row < tile.level;
    target.triangle_cells.push_back(inside ? cell_column * tile.level + cell_row : -1);
  }
}

void append_object(const fo4::nif::NifFile& nif, const fo4::nif::Shape& shape, const LodObjectCandidate& candidate,
                   const TileGroupKey& surface, const ObjectAppendContext& ctx, ObjectTile& tile) {
  if (shape.verts.size() < 3 || shape.tris.empty()) return;
  const auto vertex_count = shape.verts.size() / 3;
  CornerTransform xform;
  xform.global = fo4::nif::shape_to_world(nif, shape.block);
  xform.rotation = candidate.rotation_basis ? *candidate.rotation_basis : lod_placement_basis(candidate.rotation);
  xform.scale = candidate.scale <= 0.0f ? 1.0f : candidate.scale;
  xform.origin_x = static_cast<float>(ctx.tile_x) * k_cell_world_units_f32;
  xform.origin_y = static_cast<float>(ctx.tile_y) * k_cell_world_units_f32;
  xform.level_scale = static_cast<float>(ctx.level);
  xform.window = uv_window_of(shape, ctx.options.uv_range);
  xform.candidate = &candidate;
  xform.ctx = &ctx;

  EmitTriangleState state;
  state.group = find_group(tile, surface, xform.window);
  state.placed.assign(vertex_count, -1);
  std::vector<std::int8_t> below(ctx.terrain != nullptr ? vertex_count : 0, -1);

  for (std::size_t index = 0; index + 2 < shape.tris.size(); index += 3) {
    std::array<ObjectTileVertex, 3> corners;
    std::array<std::size_t, 3> sources{};
    std::array<bool, 3> under{};
    bool usable = true;
    for (std::size_t corner = 0; corner < 3; ++corner) {
      const auto source = static_cast<std::size_t>(shape.tris[index + corner]);
      if (source >= vertex_count) {
        usable = false;
        break;
      }
      sources[corner] = source;
      if (!build_object_corner(shape, source, xform, below, corners[corner], under[corner])) {
        ++tile.dropped_vertices;
        usable = false;
      }
    }
    if (!usable) {
      ++tile.dropped_triangles;
      continue;
    }
    if (under[0] && under[1] && under[2]) {
      ++tile.culled_triangles;
      continue;
    }
    compute_triangle_tangents(corners);
    emit_object_triangle(tile, surface, xform.window, candidate, corners, sources, state);
  }
}

void append_candidate(MeshGeometryReader& meshes, const LodObjectCandidate& candidate, const ObjectAppendContext& ctx,
                      ObjectTile& tile) {
  ++tile.objects;
  const auto& shapes = meshes.read(candidate.mesh);
  const auto* parsed_nif = meshes.nif(candidate.mesh);
  if (!shapes.has_value() || parsed_nif == nullptr) {
    ++tile.missing_meshes;
    return;
  }
  for (const auto& resolved : *shapes) {
    auto key = group_key_of(resolved, candidate, ctx.options);
    if (const auto swapped = meshes.swapped_material(resolved.shape.material, candidate.material_swap)) {
      key.material = swapped->first;
      key.textures = swapped->second.textures;
      key.alpha = resolved.shape.alpha_ref >= 0 || swapped->second.alpha_test;
      apply_source_values(key, swapped->second, ctx.options);
    }
    append_object(*parsed_nif, resolved.shape, candidate, key, ctx, tile);
  }
  ++tile.meshes;
}

ObjectTile build_from_bucket(std::vector<const LodObjectCandidate*> bucket, MeshGeometryReader& meshes,
                             const ObjectAppendContext& ctx) {
  ObjectTile tile;
  tile.level = ctx.level;
  tile.origin_cell_x = ctx.tile_x;
  tile.origin_cell_y = ctx.tile_y;
  std::vector<const LodObjectCandidate*> ordered;
  ordered.reserve(bucket.size());
  for (const auto* candidate : bucket) {
    if (candidate->persistent) ordered.push_back(candidate);
  }
  for (auto end = bucket.size(); end > 0;) {
    auto begin = end - 1;
    while (begin > 0 && bucket[begin - 1]->reference == bucket[end - 1]->reference) --begin;
    for (auto at = begin; at < end; ++at) {
      if (!bucket[at]->persistent) ordered.push_back(bucket[at]);
    }
    end = begin;
  }
  bucket = std::move(ordered);
  std::stable_sort(bucket.begin(), bucket.end(), [](const LodObjectCandidate* left, const LodObjectCandidate* right) {
    if (left->cell_x != right->cell_x) return left->cell_x < right->cell_x;
    return left->cell_y < right->cell_y;
  });
  for (const auto* candidate : bucket) {
    append_candidate(meshes, *candidate, ctx, tile);
  }
  for (auto& shape : tile.shapes) measure_shape(shape);
  return tile;
}

}  // namespace

void append_lod_object(ObjectTile& tile, const fo4::nif::NifFile& nif, const fo4::nif::Shape& shape,
                       const LodObjectCandidate& candidate, const ObjectAppendContext& context) {
  append_object(nif, shape, candidate, surface_of(nif, shape, candidate, context.options), context, tile);
}

std::pair<std::int32_t, std::int32_t> object_tile_origin_of(const LodSettings& settings, std::int32_t level,
                                                            const LodObjectCandidate& candidate) {
  const auto cell_tile_x = settings.southwest_x + floor_div(candidate.cell_x - settings.southwest_x, level) * level;
  const auto cell_tile_y = settings.southwest_y + floor_div(candidate.cell_y - settings.southwest_y, level) * level;
  return {cell_tile_x, cell_tile_y};
}

std::vector<LodTile> object_tile_origins(const LodSettings& settings, std::int32_t level,
                                         const LodCandidateCollection& candidates) {
  std::set<std::pair<std::int32_t, std::int32_t>> origins;
  for (const auto& candidate : candidates.candidates) {
    origins.insert(object_tile_origin_of(settings, level, candidate));
  }
  std::vector<LodTile> tiles;
  tiles.reserve(origins.size());
  for (const auto& origin : origins) {
    const LodTile tile{std::string{}, level, origin.first, origin.second, LodTileKind::object};
    if (check_lod_tile_placement(settings, tile) != LodTilePlacement::ok) continue;
    tiles.push_back(tile);
  }
  return tiles;
}

void append_material_loose_inputs(const archive::AssetResolver& assets, std::string_view material_path,
                                  const std::array<std::string, 3>& textures, std::vector<LodInput>& out) {
  if (!material_path.empty()) {
    if (auto file = loose_file_input(assets, lod_data_folder_path(material_path, "Materials"))) {
      out.push_back(std::move(*file));
    }
  }
  for (const auto& texture : textures) {
    if (texture.empty()) continue;
    if (auto file = loose_file_input(assets, lod_data_folder_path(texture, "Textures"))) {
      out.push_back(std::move(*file));
    }
  }
}

const std::vector<LodInput>& cached_mesh_loose_inputs(const archive::AssetResolver& assets,
                                                      MeshGeometryReader& meshes, const std::string& mesh,
                                                      ObjectLooseMeshCache& mesh_cache) {
  const auto cached = mesh_cache.find(mesh);
  if (cached != mesh_cache.end()) return cached->second;
  std::vector<LodInput> inputs;
  if (auto file = loose_file_input(assets, mesh_asset_path(mesh))) inputs.push_back(std::move(*file));
  if (const auto read = meshes.read(mesh); read.has_value()) {
    for (const auto& resolved : *read) {
      append_material_loose_inputs(assets, resolved.shape.material, resolved.material.textures, inputs);
    }
  }
  return mesh_cache.emplace(mesh, std::move(inputs)).first->second;
}

void append_swapped_material_loose_inputs(const archive::AssetResolver& assets, MeshGeometryReader& meshes,
                                          const LodObjectCandidate& candidate, std::vector<LodInput>& out) {
  if (candidate.material_swap.empty()) return;
  const auto read = meshes.read(candidate.mesh);
  if (!read.has_value()) return;
  for (const auto& resolved : *read) {
    const auto swapped = meshes.swapped_material(resolved.shape.material, candidate.material_swap);
    if (!swapped.has_value()) continue;
    append_material_loose_inputs(assets, swapped->first, swapped->second.textures, out);
  }
}

void collect_object_loose_inputs(const archive::AssetResolver& assets, const LodSettings& settings,
                                 std::string_view world, std::int32_t level,
                                 const LodCandidateCollection& candidates,
                                 std::map<std::string, std::vector<LodInput>>& out, ObjectLooseMeshCache& mesh_cache) {
  MeshGeometryReader meshes{assets};
  for (const auto& candidate : candidates.candidates) {
    const auto origin = object_tile_origin_of(settings, level, candidate);
    const LodTile tile{std::string{world}, level, origin.first, origin.second, LodTileKind::object};
    if (check_lod_tile_placement(settings, tile) != LodTilePlacement::ok) continue;
    auto& inputs = out[lod_ledger_key(tile)];
    const auto& shared = cached_mesh_loose_inputs(assets, meshes, candidate.mesh, mesh_cache);
    inputs.insert(inputs.end(), shared.begin(), shared.end());
    append_swapped_material_loose_inputs(assets, meshes, candidate, inputs);
  }
  for (auto& entry : out) {
    auto& inputs = entry.second;
    std::sort(inputs.begin(), inputs.end(),
              [](const LodInput& left, const LodInput& right) { return left.path < right.path; });
    inputs.erase(std::unique(inputs.begin(), inputs.end(),
                             [](const LodInput& left, const LodInput& right) { return left.path == right.path; }),
                 inputs.end());
  }
}

std::vector<ObjectTile> build_object_tiles(const archive::AssetResolver& assets, const LodSettings& settings,
                                           std::int32_t level, const std::vector<LodTile>& tiles,
                                           const LodCandidateCollection& candidates,
                                           const ObjectLodOptions& options) {
  std::map<std::pair<std::int32_t, std::int32_t>, std::vector<const LodObjectCandidate*>> buckets;
  for (const auto& candidate : candidates.candidates) {
    buckets[object_tile_origin_of(settings, level, candidate)].push_back(&candidate);
  }
  const std::vector<const LodObjectCandidate*> none;
  std::vector<ObjectTile> built(tiles.size());
  const auto hardware = static_cast<std::size_t>(std::thread::hardware_concurrency());
  const auto chunks = std::min<std::size_t>(tiles.size(), std::max<std::size_t>(1, hardware));
  parallel_for(chunks, [&](std::size_t chunk) {
    MeshGeometryReader meshes(assets);
    const auto begin = tiles.size() * chunk / chunks;
    const auto end = tiles.size() * (chunk + 1) / chunks;
    for (auto index = begin; index < end; ++index) {
      const auto& tile = tiles[index];
      const auto found = buckets.find({tile.x, tile.y});
      const ObjectAppendContext ctx{level, tile.x, tile.y, candidates.terrain.get(), options};
      built[index] = build_from_bucket(found == buckets.end() ? none : found->second, meshes, ctx);
    }
  });
  return built;
}

ObjectTile build_object_tile(const env::Environment& environment, const archive::AssetResolver& assets,
                             const FormKey& worldspace, const LodSettings& settings, ObjectTileCoord coord,
                             const ObjectLodOptions& options) {
  const auto candidates = collect_object_lod_candidates(environment, worldspace, coord.level);
  const std::vector<LodTile> wanted{LodTile{std::string{}, coord.level, coord.x, coord.y, LodTileKind::object}};
  const auto built = build_object_tiles(assets, settings, coord.level, wanted, candidates, options);
  return built.empty() ? ObjectTile{} : built.front();
}

ObjectTile build_object_tile(const archive::AssetResolver& assets, const LodSettings& settings,
                             std::int32_t level, std::int32_t tile_x, std::int32_t tile_y,
                             const LodCandidateCollection& candidates, const ObjectLodOptions& options) {
  const std::vector<LodTile> wanted{LodTile{std::string{}, level, tile_x, tile_y, LodTileKind::object}};
  const auto built = build_object_tiles(assets, settings, level, wanted, candidates, options);
  return built.empty() ? ObjectTile{} : built.front();
}

std::string object_tile_empty_ledger_key(const LodTile& tile) {
  std::string key = lower_copy(tile.worldspace);
  key += "|empty|object.";
  key += std::to_string(tile.level) + '.' + std::to_string(tile.x) + '.' + std::to_string(tile.y);
  return key;
}

}  // namespace fo4::lod
