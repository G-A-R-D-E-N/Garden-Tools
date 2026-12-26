#include "fo4/vehicle/vehicle_cut.hpp"

#include "../nif/shape/shape_ops_internal.hpp"
#include "../vehicle_mesh/geometry.hpp"
#include "fo4/nif/structure.hpp"
#include "fo4/vehicle_mesh/fit.hpp"
#include "vehicle_blocks.hpp"
#include "vehicle_json.hpp"

#include <algorithm>
#include <bit>
#include <cmath>
#include <map>
#include <set>
#include <stdexcept>

namespace fo4::vehicle {
namespace {

namespace write = fo4::nif::write_detail;
namespace mesh = fo4::vehicle_mesh;
using mesh::detail::V3;

constexpr std::size_t k_max_vertices = 0xFFFF;
constexpr std::size_t k_triangle_count_back = 10;
constexpr std::size_t k_vertex_count_back = 6;
constexpr std::size_t k_data_size_back = 4;
constexpr std::size_t k_full_uv_at = 16;
constexpr std::size_t k_half_uv_at = 8;
constexpr std::size_t k_slot_bytes = 4;

template <std::size_t N>
std::array<float, N> floats_of(const Json& value, const char* what) {
  if (!value.is_array() || value.size() != N) {
    throw std::invalid_argument(std::string(what) + " needs " + std::to_string(N) + " numbers");
  }
  std::array<float, N> out{};
  for (std::size_t i = 0; i < N; ++i) out[i] = detail::number_of(value[i], what);
  return out;
}

template <std::size_t N>
std::vector<std::array<float, N>> rows_of(const Json& object, const char* key) {
  std::vector<std::array<float, N>> out;
  const auto found = object.find(key);
  if (found == object.end() || found->is_null()) return out;
  if (!found->is_array()) throw std::invalid_argument(std::string(key) + " must be a list");
  for (const auto& row : *found) out.push_back(floats_of<N>(row, key));
  return out;
}

float required_number(const Json& object, const char* key) {
  const auto found = object.find(key);
  if (found == object.end() || found->is_null()) throw std::invalid_argument(std::string(key) + " is required");
  return detail::number_of(*found, key);
}

mesh::Vec3 required_point(const Json& object, const char* key) {
  const auto found = object.find(key);
  if (found == object.end() || found->is_null()) throw std::invalid_argument(std::string(key) + " is required");
  return floats_of<3>(*found, key);
}

mesh::Region part_region(const Project& project, const Part& part) {
  if (!part.region.is_null()) return region_of(part.region);
  if (part.selection.is_object()) {
    auto middles = rows_of<3>(part.selection, "middles");
    if (!middles.empty()) return mesh::PaintRegion{std::move(middles)};
  }
  if (part.kind == PartKind::lens && !project.lamps.empty() && project.lamp_radius) {
    return mesh::LampRegion{project.lamps, *project.lamp_radius};
  }
  return {};
}

template <typename T>
void fill(std::optional<T>& field, const T& value) {
  if (!field) field = value;
}

void fit_part(Part& part, std::span<const mesh::Vec3> points) {
  switch (part.kind) {
    case PartKind::wheel: {
      mesh::WheelFit fit;
      const auto region = part.region.is_null() ? mesh::Region{} : region_of(part.region);
      if (const auto* wheel = std::get_if<mesh::WheelRegion>(&region)) {
        fit = {wheel->centre, wheel->radius, wheel->width};
      } else {
        fit = mesh::fit_wheel(points);
      }
      fill(part.pivot, fit.centre);
      fill(part.radius, fit.radius);
      fill(part.width, fit.width);
      break;
    }
    case PartKind::steering_wheel: {
      const auto fit = mesh::fit_steering_wheel(points);
      fill(part.pivot, fit.hub);
      fill(part.axis, fit.axis);
      fill(part.grip_radius, fit.tube_radius);
      // Constraint: the loader reads the hands as offsets from the node's rest position.
      const Point at = *part.pivot;
      fill(part.left_hand, Point{fit.left_hand[0] - at[0], fit.left_hand[1] - at[1], fit.left_hand[2] - at[2]});
      fill(part.right_hand, Point{fit.right_hand[0] - at[0], fit.right_hand[1] - at[1], fit.right_hand[2] - at[2]});
      break;
    }
    case PartKind::boat_screw:
    case PartKind::propeller:
    case PartKind::rotor: {
      const auto fit = mesh::fit_spin(points, part.flip);
      fill(part.pivot, fit.centre);
      fill(part.axis, fit.axis);
      break;
    }
    case PartKind::flap:
    case PartKind::aileron:
    case PartKind::elevator:
    case PartKind::rudder: {
      const auto fit = mesh::fit_hinge(points, part.flip);
      fill(part.pivot, fit.pivot);
      fill(part.axis, fit.axis);
      break;
    }
    case PartKind::turret: fill(part.pivot, mesh::fit_turret_ring(points)); break;
    case PartKind::gun: {
      const auto fit = mesh::fit_gun(points);
      fill(part.pivot, fit.trunnion);
      fill(part.muzzle, fit.muzzle);
      fill(part.axis, fit.axis);
      break;
    }
    default: break;
  }
}

std::array<double, 3> weights_of(const V3& p, const mesh::detail::Corners& c) {
  using mesh::detail::dot;
  using mesh::detail::sub;
  const V3 first = sub(c[1], c[0]);
  const V3 second = sub(c[2], c[0]);
  const V3 from = sub(p, c[0]);
  const double a = dot(first, first);
  const double b = dot(first, second);
  const double d = dot(second, second);
  const double under = a * d - b * b;
  if (under > 1e-12 * a * d) {
    const double u = (d * dot(from, first) - b * dot(from, second)) / under;
    const double v = (a * dot(from, second) - b * dot(from, first)) / under;
    return {1.0 - u - v, u, v};
  }
  std::size_t start = 0;
  std::size_t end = 1;
  double longest = -1.0;
  for (std::size_t i = 0; i < 3; ++i) {
    const V3 edge = sub(c[(i + 1) % 3], c[i]);
    if (dot(edge, edge) <= longest) continue;
    longest = dot(edge, edge);
    start = i;
    end = (i + 1) % 3;
  }
  std::array<double, 3> out{};
  const V3 edge = sub(c[end], c[start]);
  const double along = longest > 0.0 ? dot(sub(p, c[start]), edge) / longest : 0.0;
  out[start] = 1.0 - along;
  out[end] = along;
  return out;
}

bool same_vertex(const mesh::Surface& after, std::size_t v, const mesh::Surface& before, std::size_t w) {
  const auto same = [&](const std::vector<float>& left, const std::vector<float>& right, std::size_t width) {
    if (left.empty()) return true;
    for (std::size_t i = 0; i < width; ++i) {
      if (left[v * width + i] != right[w * width + i]) return false;
    }
    return true;
  };
  return same(after.positions, before.positions, 3) && same(after.normals, before.normals, 3) &&
         same(after.tangents, before.tangents, 3) && same(after.bitangents, before.bitangents, 3) &&
         same(after.uvs, before.uvs, 2) && same(after.uvs2, before.uvs2, 2) && same(after.colors, before.colors, 4);
}

struct Blend {
  std::array<std::size_t, 3> from{};
  std::array<double, 3> weight{};
};

std::vector<float> blended(const std::vector<float>& values, std::size_t width, const Blend& blend) {
  std::vector<float> out(width, 0.0f);
  for (std::size_t i = 0; i < width; ++i) {
    double sum = 0.0;
    for (std::size_t c = 0; c < 3; ++c) sum += blend.weight[c] * values[blend.from[c] * width + i];
    out[i] = static_cast<float>(sum);
  }
  return out;
}

void normalise(std::vector<float>& value) {
  float size = 0.0f;
  for (const float term : value) size += term * term;
  size = std::sqrt(size);
  if (size <= 0.0f) return;
  for (float& term : value) term /= size;
}

void put_number(write::Bytes& vertex, std::size_t at, float value, bool full) {
  if (full) {
    write::write_int(vertex, at, std::bit_cast<std::uint32_t>(value));
  } else {
    write::write_int(vertex, at, write::half_bits(value));
  }
}

// Invariant: blends in the shape's own space, and keeps every byte it does not name from the heaviest corner.
write::Bytes new_vertex(const write::Bytes& block, const nif::shape_detail::Layout& layout, const nif::Shape& shape,
                        const Blend& blend) {
  const auto heaviest = static_cast<std::size_t>(std::max_element(blend.weight.begin(), blend.weight.end()) -
                                                 blend.weight.begin());
  const auto at = block.begin() +
                  static_cast<std::ptrdiff_t>(layout.vertices_at + blend.from[heaviest] * layout.stride);
  write::Bytes vertex(at, at + static_cast<std::ptrdiff_t>(layout.stride));

  const std::size_t width = layout.full ? 4 : 2;
  const auto position = blended(shape.verts, 3, blend);
  for (std::size_t axis = 0; axis < 3; ++axis) put_number(vertex, axis * width, position[axis], layout.full);

  std::size_t uv_at = layout.full ? k_full_uv_at : k_half_uv_at;
  for (const auto* uvs : {&shape.uvs, &shape.uvs2}) {
    if (uvs->empty()) continue;
    const auto uv = blended(*uvs, 2, blend);
    put_number(vertex, uv_at, uv[0], false);
    put_number(vertex, uv_at + 2, uv[1], false);
    uv_at += k_slot_bytes;
  }

  const std::size_t normal_at = layout.normal_at;
  const std::size_t tangent_at = normal_at + (layout.has_normal ? k_slot_bytes : 0);
  const std::size_t colour_at = tangent_at + (layout.has_tangent ? k_slot_bytes : 0);
  const auto put_unit = [&](std::size_t to, const std::vector<float>& values) {
    auto value = blended(values, 3, blend);
    normalise(value);
    for (std::size_t i = 0; i < 3; ++i) vertex[to + i] = std::byte{write::unit_byte(value[i])};
  };
  if (!shape.normals.empty()) put_unit(normal_at, shape.normals);
  if (!shape.tangents.empty()) put_unit(tangent_at, shape.tangents);
  if (!shape.bitangents.empty()) {
    auto bitangent = blended(shape.bitangents, 3, blend);
    normalise(bitangent);
    put_number(vertex, layout.bitangent_x_at, bitangent[0], layout.full);
    vertex[normal_at + 3] = std::byte{write::unit_byte(bitangent[1])};
    vertex[tangent_at + 3] = std::byte{write::unit_byte(bitangent[2])};
  }
  if (!shape.colors.empty()) {
    const auto colour = blended(shape.colors, 4, blend);
    for (std::size_t i = 0; i < 4; ++i) {
      vertex[colour_at + i] =
          std::byte{static_cast<std::uint8_t>(std::lround(std::clamp(colour[i], 0.0f, 1.0f) * 255.0f))};
    }
  }
  return vertex;
}

struct Chunk {
  std::vector<std::uint32_t> vertices;
  std::vector<std::uint16_t> triangles;
  std::vector<std::int32_t> owners;
};

std::vector<Chunk> chunks_of(const mesh::Surface& surface, std::span<const std::int32_t> owners) {
  std::vector<Chunk> out(1);
  std::map<std::uint32_t, std::uint16_t> local;
  for (std::size_t t = 0; t < owners.size(); ++t) {
    std::set<std::uint32_t> fresh;
    for (std::size_t c = 0; c < 3; ++c) {
      const auto v = surface.triangles[t * 3 + c];
      if (!local.contains(v)) fresh.insert(v);
    }
    if (out.back().vertices.size() + fresh.size() > k_max_vertices) {
      out.emplace_back();
      local.clear();
    }
    Chunk& chunk = out.back();
    for (std::size_t c = 0; c < 3; ++c) {
      const auto v = surface.triangles[t * 3 + c];
      const auto [found, added] = local.try_emplace(v, static_cast<std::uint16_t>(chunk.vertices.size()));
      if (added) chunk.vertices.push_back(v);
      chunk.triangles.push_back(found->second);
    }
    chunk.owners.push_back(owners[t]);
  }
  return out;
}

write::Bytes shape_block(const write::Bytes& original, const nif::shape_detail::Layout& layout, const Chunk& chunk,
                         const std::vector<write::Bytes>& vertices) {
  write::Bytes out(original.begin(), original.begin() + static_cast<std::ptrdiff_t>(layout.vertices_at));
  for (const auto v : chunk.vertices) out.insert(out.end(), vertices[v].begin(), vertices[v].end());
  for (const auto index : chunk.triangles) write::append_int(out, index);
  const auto data_size = chunk.vertices.size() * layout.stride + chunk.triangles.size() * 2;
  write::write_int(out, layout.vertices_at - k_triangle_count_back,
                   static_cast<std::uint32_t>(chunk.triangles.size() / 3));
  write::write_int(out, layout.vertices_at - k_vertex_count_back, static_cast<std::uint16_t>(chunk.vertices.size()));
  write::write_int(out, layout.vertices_at - k_data_size_back, static_cast<std::uint32_t>(data_size));
  return out;
}

struct Rewritten {
  std::uint32_t block{0};
  std::vector<write::Bytes> blocks;
  std::vector<std::vector<std::int32_t>> owners;
};

Rewritten rewrite(const nif::NifFile& source, const write::Model& model, const mesh::Surface& before,
                  const mesh::Surface& after, std::span<const std::uint32_t> from, std::size_t first,
                  std::span<const std::int32_t> owners) {
  const auto shape = nif::read_shape(source, before.block);
  if (shape.skin_ref >= 0) throw std::invalid_argument("skinned shapes cannot be cut into vehicle parts");
  const auto layout = nif::shape_detail::read_layout(source, before.block);
  const auto& original = model.blocks[before.block];

  const std::size_t count = after.positions.size() / 3;
  std::vector<std::size_t> triangle_of(count, owners.size());
  for (std::size_t t = 0; t < owners.size(); ++t) {
    for (std::size_t c = 0; c < 3; ++c) triangle_of[after.triangles[t * 3 + c]] = t;
  }
  std::vector<write::Bytes> vertices(count);
  for (std::size_t v = 0; v < count; ++v) {
    if (triangle_of[v] == owners.size()) continue;
    const std::size_t input = from[triangle_of[v]] - first;
    Blend blend;
    mesh::detail::Corners corners{};
    std::optional<std::size_t> kept;
    for (std::size_t c = 0; c < 3; ++c) {
      blend.from[c] = before.triangles[input * 3 + c];
      corners[c] = mesh::detail::vertex_at(before, before.triangles[input * 3 + c]);
      if (!kept && same_vertex(after, v, before, blend.from[c])) kept = blend.from[c];
    }
    if (kept) {
      const auto at = original.begin() + static_cast<std::ptrdiff_t>(layout.vertices_at + *kept * layout.stride);
      vertices[v].assign(at, at + static_cast<std::ptrdiff_t>(layout.stride));
      continue;
    }
    blend.weight = weights_of(mesh::detail::vertex_at(after, static_cast<std::uint32_t>(v)), corners);
    vertices[v] = new_vertex(original, layout, shape, blend);
  }

  Rewritten out;
  out.block = before.block;
  for (auto& chunk : chunks_of(after, owners)) {
    out.blocks.push_back(shape_block(original, layout, chunk, vertices));
    out.owners.push_back(std::move(chunk.owners));
  }
  return out;
}

}

vehicle_mesh::Region region_of(const Json& region) {
  if (!region.is_object()) throw std::invalid_argument("region must be an object");
  const auto found = region.find("kind");
  if (found != region.end() && !found->is_string()) throw std::invalid_argument("kind must be a string");
  const auto kind = found == region.end() ? std::string() : found->get<std::string>();
  if (kind.empty() || kind == "general") return {};
  if (kind == "wheel") {
    const auto fused = region.find("fused");
    return mesh::WheelRegion{required_point(region, "centre"), required_number(region, "radius"),
                             required_number(region, "width"),
                             fused != region.end() && fused->is_boolean() && fused->get<bool>()};
  }
  if (kind == "box") return mesh::BoxRegion{rows_of<6>(region, "boxes")};
  if (kind == "ball") return mesh::BallRegion{required_point(region, "centre"), required_number(region, "radius")};
  if (kind == "slice") {
    mesh::SliceRegion slice;
    for (const auto& row : rows_of<4>(region, "planes")) slice.planes.push_back({{row[0], row[1], row[2]}, row[3]});
    slice.limits = rows_of<6>(region, "limits");
    return slice;
  }
  if (kind == "paint") return mesh::PaintRegion{rows_of<3>(region, "middles")};
  if (kind == "lamp") return mesh::LampRegion{rows_of<3>(region, "at"), required_number(region, "radius")};
  if (kind == "rear_glass") return mesh::RearGlassRegion{rows_of<6>(region, "boxes")};
  throw std::invalid_argument("unknown region kind " + kind);
}

vehicle_mesh::CutPlan cut_plan(const Project& project) {
  mesh::CutPlan plan;
  plan.deleted = project.deleted;
  for (const auto& part : project.parts) {
    plan.parts.push_back({part.name, part_region(project, part), part.pivot, std::nullopt});
  }
  return plan;
}

void fit_parts(Project& project, const vehicle_mesh::CutResult& cut, std::vector<std::string>& warnings) {
  if (cut.parts.size() != project.parts.size()) {
    throw std::invalid_argument("the cut does not have one entry per project part");
  }
  std::vector<std::vector<std::uint32_t>> taken(project.parts.size());
  for (std::size_t t = 0; t < cut.owner.size(); ++t) {
    if (cut.owner[t] >= 0) taken[static_cast<std::size_t>(cut.owner[t])].push_back(static_cast<std::uint32_t>(t));
  }
  for (std::size_t i = 0; i < project.parts.size(); ++i) {
    Part& part = project.parts[i];
    if (cut.parts[i].unmatched > 0) {
      warnings.push_back("part " + std::to_string(i + 1) + ": " + std::to_string(cut.parts[i].unmatched) +
                         " painted triangles were matched to the nearest one");
    }
    if (taken[i].empty()) continue;
    try {
      fit_part(part, mesh::selected_points(cut.mesh, taken[i]));
    } catch (const std::invalid_argument& error) {
      warnings.push_back("part " + std::to_string(i + 1) + " could not be fitted: " + error.what());
    }
  }
  name_parts(project);
}

CutModel write_cut(const nif::NifFile& source, const vehicle_mesh::Mesh& input, const vehicle_mesh::CutResult& cut) {
  if (input.surfaces.size() != cut.mesh.surfaces.size()) {
    throw std::invalid_argument("the cut is not of this mesh");
  }
  auto model = write::load_model(source);
  CutModel out;
  std::vector<Rewritten> changed;
  std::size_t input_first = 0;
  std::size_t result_first = 0;
  for (std::size_t s = 0; s < input.surfaces.size(); ++s) {
    const auto& before = input.surfaces[s];
    const auto& after = cut.mesh.surfaces[s];
    const std::size_t had = before.triangles.size() / 3;
    const std::size_t has = after.triangles.size() / 3;
    const std::span<const std::int32_t> owners(cut.owner.data() + result_first, has);
    const std::span<const std::uint32_t> from(cut.source.data() + result_first, has);
    bool same = had == has;
    for (std::size_t t = 0; same && t < has; ++t) same = from[t] == input_first + t;
    if (has == 0) {
      out.assignments.push_back({before.block, std::vector<std::int32_t>(had, k_deleted_triangle)});
    } else if (!same) {
      changed.push_back(rewrite(source, model, before, after, from, input_first, owners));
    } else if (std::any_of(owners.begin(), owners.end(),
                           [](std::int32_t owner) { return owner != k_body_triangle; })) {
      out.assignments.push_back({before.block, {owners.begin(), owners.end()}});
    }
    input_first += had;
    result_first += has;
  }

  for (const auto& shape : changed) {
    model.blocks[shape.block] = shape.blocks.front();
    model.block_type_index[shape.block] = detail::type_index(model, std::string(detail::k_plain_shape));
    out.assignments.push_back({shape.block, shape.owners.front()});
  }
  out.bytes = write::serialize(model);

  for (const auto& shape : changed) {
    for (std::size_t c = 1; c < shape.blocks.size(); ++c) {
      out.bytes = nif::duplicate_block(nif::read_nif(out.bytes), shape.block);
      const auto file = nif::read_nif(out.bytes);
      const auto copy = static_cast<std::uint32_t>(file.blocks().size() - 1);
      const auto parent = nif::shape_parent_node(file, shape.block);
      if (parent < 0) throw std::invalid_argument("a shape that needs splitting hangs under no node");
      out.bytes = nif::append_child(file, file.nodes()[static_cast<std::size_t>(parent)].block, copy);
      auto edited = write::load_model(nif::read_nif(out.bytes));
      edited.blocks[copy] = shape.blocks[c];
      out.bytes = write::serialize(edited);
      out.assignments.push_back({copy, shape.owners[c]});
      out.warnings.push_back("a shape passed 65535 vertices and was split in two or more");
    }
  }
  return out;
}

namespace {

struct Marked {
  CutModel model;
  Project project;
  std::vector<std::string> warnings;
};

Marked mark(const nif::NifFile& source, const Project& requested) {
  Marked out;
  out.project = requested;
  const auto input = mesh::bake_mesh(source, out.warnings);
  const auto cut = mesh::cut_mesh(input, cut_plan(out.project));
  fit_parts(out.project, cut, out.warnings);
  out.model = write_cut(source, input, cut);
  out.warnings.insert(out.warnings.end(), out.model.warnings.begin(), out.model.warnings.end());
  if (!out.project.collision_shapes.empty()) {
    const auto original = source.blocks().size();
    const auto written = nif::read_nif(out.model.bytes);
    for (std::uint32_t block = static_cast<std::uint32_t>(original); block < written.blocks().size(); ++block) {
      if (!nif::is_shape_block_type(written.blocks()[block].type)) continue;
      const auto name = nif::read_shape(written, block).name;
      const auto chosen = requested.collision_shapes;
      const bool copied = std::any_of(chosen.begin(), chosen.end(), [&](std::uint32_t from) {
        return from < original && nif::is_shape_block_type(source.blocks()[from].type) &&
               nif::read_shape(source, from).name == name;
      });
      if (copied) out.project.collision_shapes.push_back(block);
    }
  }
  return out;
}

}

VehicleModel export_marked_nif(const nif::NifFile& source, const Project& project) {
  auto marked = mark(source, project);
  auto out = export_vehicle_nif(nif::read_nif(marked.model.bytes), marked.project, marked.model.assignments);
  out.project.collision_shapes = project.collision_shapes;
  out.warnings.insert(out.warnings.begin(), marked.warnings.begin(), marked.warnings.end());
  return out;
}

nif::FbxResult export_marked_fbx(const nif::NifFile& source, const Project& project) {
  auto marked = mark(source, project);
  auto out = export_vehicle_fbx(nif::read_nif(marked.model.bytes), marked.project, marked.model.assignments);
  out.warnings.insert(out.warnings.begin(), marked.warnings.begin(), marked.warnings.end());
  return out;
}

}
