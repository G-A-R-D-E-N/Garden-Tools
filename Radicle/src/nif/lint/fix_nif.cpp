#include "../write/write_model.hpp"
#include "fo4/nif/collision/collision.hpp"
#include "fo4/nif/shader.hpp"
#include "../nif_internal.hpp"
#include "../write/write_edit_internal.hpp"
#include "../import/import_mesh.hpp"
#include "fo4/nif/skin/skin.hpp"
#include "fo4/nif/vertex_desc.hpp"

#include <bit>
#include <cctype>
#include <exception>
#include <limits>

// --- lint_internal.hpp ---
namespace fo4::nif {

std::size_t bounding_sphere_offset(const NifFile& nif, std::uint32_t block);
bool bounding_sphere_misses(const NifFile& nif, const Shape& shape);
std::optional<std::array<float, 4>> fitted_bounding_sphere(const Shape& shape);
bool finite_position(const Shape& shape, std::size_t v);
std::string relative_texture_path(std::string_view path);

struct VertexRun {
  std::size_t first;
  std::size_t stride;
  std::uint32_t flags;
  std::uint32_t data_size;
};
VertexRun vertex_run(const NifFile& nif, std::uint32_t block);
bool repairs_triangles(const NifFile& nif, const Shape& shape);
bool repeats_a_vertex(const Shape& shape, std::size_t triangle);
std::vector<std::uint16_t> triangles_after_fix(const NifFile& nif, const Shape& shape);
void lint_fixes(const NifFile& nif, write_detail::Model& model, std::string_view check);
std::vector<std::string> parse_texture_slots(const write_detail::Bytes& bytes, write_detail::Bytes& tail);

}

// --- lint_checks.cpp ---
namespace fo4::nif {
namespace {

constexpr std::size_t k_sphere_fixed_bytes = 72;
constexpr std::string_view k_textures_folder = "textures";
constexpr std::string_view k_sub_index_type = "BSSubIndexTriShape";
constexpr std::size_t k_segment_head_bytes = 12;
constexpr std::size_t k_subsegment_bytes = 16;
constexpr std::size_t k_per_segment_head_bytes = 8;

bool is_separator(char ch) { return ch == '\\' || ch == '/'; }

bool is_textures_folder(std::string_view segment) {
  return segment.size() == k_textures_folder.size() &&
         std::equal(segment.begin(), segment.end(), k_textures_folder.begin(),
                    [](char a, char b) { return std::tolower(static_cast<unsigned char>(a)) == b; });
}

std::string where(const Shape& shape) {
  return "shape '" + shape.name + "' (block " + std::to_string(shape.block) + ")";
}

std::string leaf_name(std::string_view path) {
  const auto cut = path.find_last_of("\\/");
  return std::string(cut == std::string_view::npos ? path : path.substr(cut + 1));
}

template <typename Probe>
VerifyFaults shape_faults(const std::vector<Shape>& shapes, Probe probe) {
  VerifyFaults found;
  for (const auto& shape : shapes) {
    if (auto fault = probe(shape); !fault.empty()) found.add(std::move(fault));
  }
  return found;
}

VerifyFaults relocatable_texture_faults(const std::vector<Shape>& shapes) {
  VerifyFaults found;
  for (const auto& shape : shapes) {
    for (const auto& path : shape.textures) {
      const auto relative = relative_texture_path(path);
      if (!relative.empty()) {
        found.add(where(shape) + " texture '" + path + "' can be made relative to '" + relative + "'");
      }
    }
  }
  return found;
}

std::array<float, 4> stored_sphere(const NifFile& nif, const Shape& shape) {
  auto cursor = detail::block_cursor(nif, shape.block);
  cursor.read_bytes(bounding_sphere_offset(nif, shape.block));
  std::array<float, 4> sphere{};
  for (float& value : sphere) value = cursor.read_f32();
  return sphere;
}

bool invalid_radius(float radius) { return !std::isfinite(radius) || radius < 0.0f; }

bool invalid_centre(const std::array<float, 4>& sphere) {
  return !std::isfinite(sphere[0]) || !std::isfinite(sphere[1]) || !std::isfinite(sphere[2]);
}

std::string sphere_fault(const NifFile& nif, const Shape& shape) {
  if (shape.verts.empty() || !bounding_sphere_misses(nif, shape)) return {};
  const auto sphere = stored_sphere(nif, shape);
  if (invalid_radius(sphere[3])) return where(shape) + " has an invalid bounding sphere radius";
  if (invalid_centre(sphere)) return where(shape) + " has an invalid bounding sphere centre";
  if (!fitted_bounding_sphere(shape)) {
    return where(shape) + " has no bounding sphere that fits its vertices in finite floats";
  }
  return where(shape) + " has no bounding sphere";
}

bool sphere_repairable(const NifFile& nif, const std::vector<Shape>& shapes) {
  return std::all_of(shapes.begin(), shapes.end(), [&nif](const Shape& shape) {
    return shape.verts.empty() || !bounding_sphere_misses(nif, shape) || fitted_bounding_sphere(shape).has_value();
  });
}

VerifyFaults repeated_vertex_faults(const NifFile& nif, const std::vector<Shape>& shapes) {
  VerifyFaults found;
  for (const auto& shape : shapes) {
    if (!repairs_triangles(nif, shape)) continue;
    std::size_t count = 0;
    for (std::size_t triangle = 0; triangle < shape.tris.size() / 3; ++triangle) {
      if (repeats_a_vertex(shape, triangle)) ++count;
    }
    if (count == 0) continue;
    found.add(where(shape) + " has " + std::to_string(count) + " triangle(s) that name a vertex twice");
    found.count += count - 1;
  }
  return found;
}

VerifyFaults unused_string_faults(const NifFile& nif) {
  const auto& strings = nif.strings();
  std::vector<bool> used(strings.size(), false);
  for (const auto& block : nif.blocks()) {
    write_detail::mark_string_hits(std::span(nif.bytes()).subspan(block.offset, block.size), used);
  }
  VerifyFaults found;
  for (std::size_t index = 0; index < strings.size(); ++index) {
    if (!used[index] && !strings[index].empty()) {
      found.add("string " + std::to_string(index) + " '" + strings[index] + "' is used by no block");
    }
  }
  return found;
}

std::string segment_sidecar(const NifFile& nif, std::uint32_t block) {
  const auto run = vertex_run(nif, block);
  if (run.data_size == 0) return {};
  auto cursor = detail::block_cursor(nif, block);
  cursor.seek(run.first + run.data_size);
  cursor.read_u32();
  const auto segments = cursor.read_u32();
  const auto total = cursor.read_u32();
  for (std::uint32_t segment = 0; segment < segments; ++segment) {
    cursor.read_bytes(k_segment_head_bytes);
    const auto subsegments = cursor.read_u32();
    cursor.read_bytes(k_subsegment_bytes * static_cast<std::size_t>(subsegments));
  }
  if (segments >= total) return {};
  const auto shared_segments = cursor.read_u32();
  const auto shared_total = cursor.read_u32();
  cursor.read_bytes(4 * static_cast<std::size_t>(shared_segments));
  for (std::uint32_t entry = 0; entry < shared_total; ++entry) {
    cursor.read_bytes(k_per_segment_head_bytes);
    const auto cut_offsets = cursor.read_u32();
    cursor.read_bytes(4 * static_cast<std::size_t>(cut_offsets));
  }
  const auto length = cursor.read_u16();
  const auto text = cursor.read_bytes(length);
  return std::string(reinterpret_cast<const char*>(text.data()), text.size());
}

std::string sidecar_fault(const NifFile& nif, const Shape& shape, const SidecarProbe& readable) {
  if (!readable || nif.blocks()[shape.block].type != k_sub_index_type) return {};
  std::string sidecar;
  try {
    sidecar = segment_sidecar(nif, shape.block);
  } catch (const parse_error& error) {
    return where(shape) + " segment data does not parse: " + error.parse_message();
  }
  if (!sidecar.empty() && !readable(leaf_name(sidecar))) {
    return where(shape) + " names sidecar '" + sidecar + "', which cannot be read beside the mesh";
  }
  return {};
}

}

std::size_t bounding_sphere_offset(const NifFile& nif, std::uint32_t block) {
  auto cursor = detail::block_cursor(nif, block);
  cursor.read_i32();
  return k_sphere_fixed_bytes + 4 * static_cast<std::size_t>(cursor.read_u32());
}

bool finite_position(const Shape& shape, std::size_t v) {
  return std::isfinite(shape.verts[v]) && std::isfinite(shape.verts[v + 1]) && std::isfinite(shape.verts[v + 2]);
}

std::optional<std::array<float, 4>> fitted_bounding_sphere(const Shape& shape) {
  constexpr double inf = std::numeric_limits<double>::infinity();
  std::array<double, 3> low{inf, inf, inf};
  std::array<double, 3> high{-inf, -inf, -inf};
  for (std::size_t v = 0; v + 2 < shape.verts.size(); v += 3) {
    if (!finite_position(shape, v)) continue;
    for (std::size_t k = 0; k < 3; ++k) {
      low[k] = std::min(low[k], static_cast<double>(shape.verts[v + k]));
      high[k] = std::max(high[k], static_cast<double>(shape.verts[v + k]));
    }
  }
  std::array<double, 3> centre{};
  for (std::size_t k = 0; k < 3; ++k) centre[k] = (low[k] + high[k]) * 0.5;
  double radius_sq = 0.0;
  for (std::size_t v = 0; v + 2 < shape.verts.size(); v += 3) {
    if (!finite_position(shape, v)) continue;
    double distance_sq = 0.0;
    for (std::size_t k = 0; k < 3; ++k) {
      const double d = static_cast<double>(shape.verts[v + k]) - centre[k];
      distance_sq += d * d;
    }
    radius_sq = std::max(radius_sq, distance_sq);
  }
  const std::array<float, 4> sphere{static_cast<float>(centre[0]), static_cast<float>(centre[1]),
                                    static_cast<float>(centre[2]), static_cast<float>(std::sqrt(radius_sq))};
  for (const float value : sphere) {
    if (!std::isfinite(value)) return std::nullopt;
  }
  return sphere;
}

bool bounding_sphere_misses(const NifFile& nif, const Shape& shape) {
  if (shape.skin_ref >= 0) return false;
  const auto sphere = stored_sphere(nif, shape);
  const bool invalid = invalid_radius(sphere[3]) || invalid_centre(sphere);
  if (sphere[3] != 0.0f && !invalid) return false;
  for (std::size_t v = 0; v + 2 < shape.verts.size(); v += 3) {
    if (!finite_position(shape, v)) continue;
    if (invalid) return true;
    for (std::size_t k = 0; k < 3; ++k) {
      if (shape.verts[v + k] != sphere[k]) return true;
    }
  }
  return false;
}

std::string relative_texture_path(std::string_view path) {
  const bool absolute = (path.size() >= 2 && path[1] == ':') || (!path.empty() && is_separator(path.front()));
  if (!absolute) return {};
  for (std::size_t begin = 0; begin < path.size();) {
    const auto end = path.find_first_of("\\/", begin);
    if (end == std::string_view::npos) break;
    if (is_textures_folder(path.substr(begin, end - begin)) && end + 1 < path.size()) {
      return std::string(path.substr(begin));
    }
    begin = end + 1;
  }
  return {};
}

VertexRun vertex_run(const NifFile& nif, std::uint32_t block) {
  auto cursor = detail::block_cursor(nif, block);
  detail::read_av_header(cursor, nif);
  cursor.read_i32();
  cursor.read_bytes(16);
  cursor.read_bytes(12);
  const auto descriptor_low = cursor.read_u32();
  const auto descriptor_high = cursor.read_u32();
  const auto descriptor =
      static_cast<std::uint64_t>(descriptor_low) | (static_cast<std::uint64_t>(descriptor_high) << 32U);
  cursor.read_u32();
  cursor.read_u16();
  const auto data_size = cursor.read_u32();
  return {cursor.position(), static_cast<std::size_t>(descriptor & 0xFU) * 4,
          static_cast<std::uint32_t>(descriptor >> 44U), data_size};
}

bool repairs_triangles(const NifFile& nif, const Shape& shape) {
  const auto& type = nif.blocks()[shape.block].type;
  return type == "BSTriShape" || type == "BSDynamicTriShape";
}

bool repeats_a_vertex(const Shape& shape, std::size_t triangle) {
  const auto a = shape.tris[3 * triangle];
  const auto b = shape.tris[3 * triangle + 1];
  const auto c = shape.tris[3 * triangle + 2];
  return a == b || b == c || a == c;
}

std::vector<std::uint16_t> triangles_after_fix(const NifFile& nif, const Shape& shape) {
  if (!repairs_triangles(nif, shape)) return shape.tris;
  std::vector<std::uint16_t> kept;
  for (std::size_t triangle = 0; triangle < shape.tris.size() / 3; ++triangle) {
    if (repeats_a_vertex(shape, triangle)) continue;
    for (std::size_t slot = 0; slot < 3; ++slot) kept.push_back(shape.tris[3 * triangle + slot]);
  }
  if (kept.empty()) return shape.tris;
  return kept;
}

std::vector<VerifyCheck> lint_checks(const NifFile& nif, const std::vector<Shape>& shapes,
                                     const SidecarProbe& sidecar_readable) {
  const bool triangles_fixable = std::all_of(shapes.begin(), shapes.end(), [&nif](const Shape& shape) {
    if (!repairs_triangles(nif, shape)) return true;
    bool repeated = false;
    bool valid = false;
    for (std::size_t triangle = 0; triangle < shape.tris.size() / 3; ++triangle) {
      if (repeats_a_vertex(shape, triangle)) repeated = true;
      else valid = true;
    }
    return !repeated || valid;
  });
  const auto spheres = shape_faults(shapes, [&nif](const Shape& shape) { return sphere_fault(nif, shape); });
  const auto sidecars =
      shape_faults(shapes, [&](const Shape& shape) { return sidecar_fault(nif, shape, sidecar_readable); });
  return {
      verify_check("absolute texture paths can be made relative", relocatable_texture_faults(shapes), true),
      verify_check("rigid shapes carry a bounding sphere", spheres, sphere_repairable(nif, shapes)),
      verify_check("no triangles name a vertex twice", repeated_vertex_faults(nif, shapes), triangles_fixable),
      verify_check("no unused strings in the header string table", unused_string_faults(nif), true),
      verify_check("named SSF sidecars that exist beside the mesh are readable", sidecars),
  };
}

}

// --- lint_fixes.cpp ---
namespace fo4::nif {

std::vector<std::string> parse_texture_slots(const write_detail::Bytes& bytes, write_detail::Bytes& tail) {
  binary::Cursor cursor(bytes, 0);
  const auto count = cursor.read_u32();
  std::vector<std::string> slots;
  for (std::uint32_t slot = 0; slot < count; ++slot) {
    const auto text = cursor.read_bytes(cursor.read_u32());
    slots.emplace_back(reinterpret_cast<const char*>(text.data()), text.size());
  }
  tail.assign(bytes.begin() + static_cast<std::ptrdiff_t>(cursor.position()), bytes.end());
  return slots;
}

namespace {

using namespace write_detail;

void relocate_texture_paths(Model& model, std::uint32_t block) {
  Bytes tail;
  const auto slots = parse_texture_slots(model.blocks[block], tail);
  Bytes rebuilt;
  append_int(rebuilt, static_cast<std::uint32_t>(slots.size()));
  bool changed = false;
  for (const auto& path : slots) {
    const auto relative = relative_texture_path(path);
    changed = changed || !relative.empty();
    append_sized(rebuilt, relative.empty() ? path : relative);
  }
  rebuilt.insert(rebuilt.end(), tail.begin(), tail.end());
  if (changed) model.blocks[block] = rebuilt;
}

void refit_bounding_sphere(const NifFile& nif, Model& model, const Shape& shape) {
  const auto fitted = fitted_bounding_sphere(shape);
  if (!fitted) {
    throw parse_error(nif.blocks()[shape.block].offset,
                      "bounding sphere of shape '" + shape.name + "' cannot be represented as finite floats");
  }
  const std::vector<float> sphere(fitted->begin(), fitted->end());
  edit_detail::write_floats(nif, model, shape.block, bounding_sphere_offset(nif, shape.block), sphere);
}

void drop_repeated_vertex_triangles(const NifFile& nif, Model& model, const Shape& shape) {
  const auto kept = triangles_after_fix(nif, shape);
  if (kept.size() == shape.tris.size()) return;
  const auto run = vertex_run(nif, shape.block);
  const auto& bytes = model.blocks[shape.block];
  const auto vertex_count = read_int<std::uint16_t>(bytes, run.first - 6);
  const auto vertex_end = run.first + static_cast<std::size_t>(vertex_count) * run.stride;
  const auto block_end = run.first + run.data_size;
  Bytes rebuilt(bytes.begin(), bytes.begin() + static_cast<std::ptrdiff_t>(run.first - 10));
  append_int(rebuilt, static_cast<std::uint32_t>(kept.size() / 3));
  append_int(rebuilt, vertex_count);
  append_int(rebuilt, static_cast<std::uint32_t>(vertex_end - run.first + kept.size() * 2));
  rebuilt.insert(rebuilt.end(), bytes.begin() + static_cast<std::ptrdiff_t>(run.first),
                 bytes.begin() + static_cast<std::ptrdiff_t>(vertex_end));
  for (const auto index : kept) append_int(rebuilt, index);
  rebuilt.insert(rebuilt.end(), bytes.begin() + static_cast<std::ptrdiff_t>(block_end), bytes.end());
  model.blocks[shape.block] = std::move(rebuilt);
}

void free_unused_strings(Model& model) {
  std::vector<bool> used(model.strings.size(), false);
  for (const auto& bytes : model.blocks) write_detail::mark_string_hits(bytes, used);
  for (std::size_t index = 0; index < used.size(); ++index) {
    if (!used[index]) model.strings[index].clear();
  }
}

}

void lint_fixes(const NifFile& nif, Model& model, std::string_view check) {
  for (std::uint32_t block = 0; block < nif.blocks().size(); ++block) {
    if ((check.empty() || check == "absolute texture paths can be made relative") &&
        nif.blocks()[block].type == edit_detail::k_texture_set_type) relocate_texture_paths(model, block);
  }
  for (const auto& shape : read_shapes(nif)) {
    if ((check.empty() || check == "rigid shapes carry a bounding sphere") &&
        !shape.verts.empty() && bounding_sphere_misses(nif, shape)) refit_bounding_sphere(nif, model, shape);
    if (check.empty() || check == "no triangles name a vertex twice") drop_repeated_vertex_triangles(nif, model, shape);
  }
  if (check.empty() || check == "no unused strings in the header string table") free_unused_strings(model);
}

}

// --- fix_nif.cpp ---
namespace fo4::nif {
namespace {

using import_detail::Mesh;
using namespace write_detail;

constexpr std::uint32_t k_has_uv2 = 1U << 2;
constexpr std::uint32_t k_full_precision = 1U << 10;
constexpr std::size_t k_full_head = 16;
constexpr std::size_t k_half_head = 8;
constexpr std::size_t k_full_bitangent_x = 12;
constexpr std::size_t k_half_bitangent_x = 6;
constexpr std::size_t k_uv_bytes = 4;
constexpr std::size_t k_extra_count_at = 4;
constexpr std::size_t k_extra_refs_at = 8;
constexpr std::size_t k_shader_name_at = 4;
constexpr std::size_t k_bsx_flags_at = 4;
constexpr std::string_view k_blanks = " \t\r\n";
constexpr std::string_view k_bsx_type = "BSXFlags";
constexpr std::string_view k_bsx_name = "BSX";
constexpr std::string_view k_shader_type = "BSLightingShaderProperty";
constexpr std::string_view k_texture_set_type = "BSShaderTextureSet";

Mesh shape_mesh(const Shape& shape) {
  Mesh mesh;
  for (std::size_t v = 0; v + 2 < shape.verts.size(); v += 3) {
    mesh.positions.push_back({shape.verts[v], shape.verts[v + 1], shape.verts[v + 2]});
  }
  for (std::size_t v = 0; v + 2 < shape.normals.size(); v += 3) {
    mesh.normals.push_back({shape.normals[v], shape.normals[v + 1], shape.normals[v + 2]});
  }
  for (std::size_t v = 0; v + 1 < shape.uvs.size(); v += 2) {
    mesh.uvs.push_back({shape.uvs[v], shape.uvs[v + 1]});
  }
  mesh.tris.assign(shape.tris.begin(), shape.tris.end());
  return mesh;
}

void rewrite_tangent_frame(const NifFile& nif, Model& model, const Shape& shape) {
  if (shape.normals.empty() || shape.tangents.empty() || shape.uvs.empty()) return;
  const auto run = vertex_run(nif, shape.block);
  const bool full = (run.flags & k_full_precision) != 0;
  const std::size_t uv2_bytes = (run.flags & k_has_uv2) != 0 ? k_uv_bytes : std::size_t{0};
  auto mesh = shape_mesh(shape);
  import_detail::add_tangent_frame(mesh);
  auto& bytes = model.blocks[shape.block];
  for (std::size_t v = 0; v < mesh.positions.size(); ++v) {
    const auto vertex = run.first + v * run.stride;
    const auto& tangent = mesh.tangents[v];
    const auto& bitangent = mesh.bitangents[v];
    if (full) {
      write_int(bytes, vertex + k_full_bitangent_x, std::bit_cast<std::uint32_t>(bitangent[0]));
    } else {
      write_int(bytes, vertex + k_half_bitangent_x, half_bits(bitangent[0]));
    }
    const auto normal = vertex + (full ? k_full_head : k_half_head) + k_uv_bytes + uv2_bytes;
    bytes[normal + 3] = std::byte{unit_byte(bitangent[1])};
    for (std::size_t k = 0; k < 3; ++k) bytes[normal + 4 + k] = std::byte{unit_byte(tangent[k])};
    bytes[normal + 7] = std::byte{unit_byte(bitangent[2])};
  }
}

std::string_view trim_blanks(std::string_view text) {
  const auto first = text.find_first_not_of(k_blanks);
  if (first == std::string_view::npos) return {};
  return text.substr(first, text.find_last_not_of(k_blanks) - first + 1);
}

void trim_shader_name(Model& model, std::uint32_t block) {
  binary::Cursor cursor(model.blocks[block], 0);
  cursor.read_u32();
  const auto index = cursor.read_i32();
  if (index < 0 || static_cast<std::size_t>(index) >= model.strings.size()) return;
  const std::string name = model.strings[static_cast<std::size_t>(index)];
  const auto trimmed = trim_blanks(name);
  if (trimmed.size() == name.size()) return;
  write_int(model.blocks[block], k_shader_name_at, intern_string(model, std::string(trimmed)));
}

void trim_texture_set(Model& model, std::uint32_t block) {
  Bytes tail;
  const auto slots = parse_texture_slots(model.blocks[block], tail);
  Bytes trimmed;
  append_int(trimmed, static_cast<std::uint32_t>(slots.size()));
  bool changed = false;
  for (const auto& path : slots) {
    const auto kept = trim_blanks(path);
    changed = changed || kept.size() != path.size();
    append_sized(trimmed, kept);
  }
  trimmed.insert(trimmed.end(), tail.begin(), tail.end());
  if (changed) model.blocks[block] = trimmed;
}

void clear_editor_marker(Model& model, std::uint32_t block) {
  binary::Cursor cursor(model.blocks[block], 0);
  cursor.read_i32();
  const auto word = cursor.read_u32();
  if ((word & k_bsx_editor_marker_bit) == 0) return;
  write_int(model.blocks[block], k_bsx_flags_at, word & ~k_bsx_editor_marker_bit);
}

std::vector<std::int32_t> extra_refs(const Model& model, std::uint32_t block) {
  binary::Cursor cursor(model.blocks[block], 0);
  cursor.read_i32();
  const auto count = cursor.read_u32();
  std::vector<std::int32_t> refs;
  for (std::uint32_t i = 0; i < count; ++i) refs.push_back(cursor.read_i32());
  return refs;
}

bool has_bsx(const Model& model, std::uint32_t root) {
  const auto refs = extra_refs(model, root);
  return std::any_of(refs.begin(), refs.end(), [&model](std::int32_t ref) {
    return ref >= 0 && static_cast<std::size_t>(ref) < model.blocks.size() &&
           write_detail::block_type(model, static_cast<std::uint32_t>(ref)) == k_bsx_type;
  });
}

std::uint16_t type_index(Model& model, std::string_view type) {
  auto found = std::find(model.block_types.begin(), model.block_types.end(), std::string(type));
  if (found == model.block_types.end()) {
    model.block_types.emplace_back(type);
    found = model.block_types.end() - 1;
  }
  return static_cast<std::uint16_t>(found - model.block_types.begin());
}

void attach_bsx(Model& model, std::uint32_t root) {
  const auto type = type_index(model, k_bsx_type);
  Bytes flags;
  append_int(flags, intern_string(model, std::string(k_bsx_name)));
  append_int(flags, std::uint32_t{0});
  model.blocks.push_back(std::move(flags));
  model.block_type_index.push_back(type);
  Bytes ref;
  append_int(ref, static_cast<std::int32_t>(model.blocks.size() - 1));
  const auto count = extra_refs(model, root).size();
  auto& bytes = model.blocks[root];
  bytes.insert(bytes.begin() + static_cast<std::ptrdiff_t>(k_extra_refs_at + 4 * count), ref.begin(), ref.end());
  write_int(bytes, k_extra_count_at, static_cast<std::uint32_t>(count + 1));
}

void require_same_shapes(const NifFile& nif, const Bytes& bytes, bool repair_triangles) {
  const auto before = read_shapes(nif);
  const auto after = read_shapes(read_nif(bytes));
  if (before.size() != after.size()) {
    throw std::runtime_error("internal error: the fixed NIF has a different shape count");
  }
  const auto bits = [](float value) { return std::bit_cast<std::uint32_t>(value); };
  const auto same = [&bits](const auto& a, const auto& b) { return std::ranges::equal(a, b, {}, bits, bits); };
  for (std::size_t i = 0; i < before.size(); ++i) {
    if (!same(after[i].verts, before[i].verts) || !same(after[i].uvs, before[i].uvs) ||
        !same(after[i].normals, before[i].normals) ||
        after[i].tris != (repair_triangles ? triangles_after_fix(nif, before[i]) : before[i].tris) ||
        after[i].warning != before[i].warning) {
      throw std::runtime_error("internal error: the fixed NIF does not read back as the same shapes");
    }
  }
}

}

std::vector<std::byte> fix_nif(const NifFile& nif) {
  return fix_nif(nif, {});
}

std::vector<std::byte> fix_nif(const NifFile& nif, std::string_view check) {
  if (!check.empty() && check != "no editor markers" && check != "absolute texture paths can be made relative" &&
      check != "rigid shapes carry a bounding sphere" && check != "no triangles name a vertex twice" &&
      check != "no unused strings in the header string table" && check != "regenerate tangent frames")
    throw std::invalid_argument("unknown NIF repair check");
  if (nif.roots().empty()) throw parse_error(0, "NIF has no root block");
  const auto root = nif.roots().front();
  if (check.empty() && nif.node_for_block(root) < 0) {
    throw parse_error(nif.blocks().at(root).offset, "root block is not a node, so BSXFlags cannot be attached");
  }
  auto model = write_detail::load_model(nif);
  if (check == "regenerate tangent frames") for (const auto& shape : read_shapes(nif)) rewrite_tangent_frame(nif, model, shape);
  for (std::uint32_t block = 0; block < nif.blocks().size(); ++block) {
    const auto& type = nif.blocks()[block].type;
    if (check.empty() && type == k_shader_type) trim_shader_name(model, block);
    if (check.empty() && type == k_texture_set_type) trim_texture_set(model, block);
    if ((check.empty() || check == "no editor markers") && type == k_bsx_type) clear_editor_marker(model, block);
  }
  lint_fixes(nif, model, check);
  if (check.empty() && !has_bsx(model, root)) attach_bsx(model, root);
  auto bytes = write_detail::serialize(model);
  require_same_shapes(nif, bytes, check.empty() || check == "no triangles name a vertex twice");
  return bytes;
}

}

// --- verify.cpp ---
namespace fo4::nif {
namespace {

std::string texture_path_fault(const std::string& path) {
  if (path.size() >= 2 && path[1] == ':') return "is a drive-letter path";
  if (!path.empty() && (path.front() == '/' || path.front() == '\\')) return "is an absolute path";
  return {};
}

template <typename Probe>
VerifyCheck shape_check(std::string name, const std::vector<Shape>& shapes, Probe probe) {
  return verify_check(std::move(name), shape_faults(shapes, [&probe](const Shape& shape) {
                        auto fault = probe(shape);
                        return fault.empty() ? fault : where(shape) + " " + fault;
                      }));
}

VerifyFaults texture_path_faults(const std::vector<Shape>& shapes) {
  VerifyFaults found;
  for (const auto& shape : shapes) {
    for (const auto& path : shape.textures) {
      if (auto fault = texture_path_fault(path); !fault.empty()) {
        found.add(where(shape) + " texture '" + path + "' " + fault);
      }
    }
  }
  return found;
}

VerifyFaults parent_faults(const NifFile& nif) {
  VerifyFaults found;
  for (const auto& node : nif.nodes()) {
    for (const auto child : node.children) {
      if (nif.parent(child) == static_cast<std::int32_t>(node.block)) continue;
      found.add("block " + std::to_string(child) + " is listed under node " + std::to_string(node.block) +
                " but its parent is " + std::to_string(nif.parent(child)));
    }
  }
  return found;
}

VerifyFaults editor_marker_faults(const NifFile& nif) {
  VerifyFaults found;
  for (std::size_t block = 0; block < nif.blocks().size(); ++block) {
    if (nif.blocks()[block].type != "BSXFlags") continue;
    try {
      if (!is_editor_marker(read_bsx_flags(nif, static_cast<std::uint32_t>(block)))) continue;
    } catch (const parse_error& error) {
      found.add("block " + std::to_string(block) + ": " + error.parse_message());
      continue;
    }
    found.add("block " + std::to_string(block) + " sets the BSX editor-marker bit");
  }
  return found;
}

VerifyFaults descriptor_faults(const NifFile& nif) {
  VerifyFaults found;
  for (std::size_t block = 0; block < nif.blocks().size(); ++block) {
    if (!is_shape_block_type(nif.blocks()[block].type)) continue;
    VertexDesc desc;
    try {
      desc = read_vertex_desc(nif, static_cast<std::uint32_t>(block));
    } catch (const parse_error&) {
      continue;
    }
    if (const auto fault = vertex_layout_fault(desc); !fault.empty()) {
      found.add("block " + std::to_string(block) + " " + fault);
    }
  }
  return found;
}

std::vector<Shape> read_shapes_for_verify(const NifFile& nif, VerifyFaults& found) {
  std::vector<Shape> shapes;
  for (std::size_t block = 0; block < nif.blocks().size(); ++block) {
    if (!is_shape_block_type(nif.blocks()[block].type)) continue;
    try {
      shapes.push_back(read_shape(nif, static_cast<std::uint32_t>(block)));
    } catch (const parse_error& error) {
      found.add("block " + std::to_string(block) + ": " + error.parse_message());
    }
  }
  return shapes;
}

std::string collision_finding_text(const CollisionFinding& finding) {
  const auto prefix = "block " + std::to_string(finding.block) + " ";
  switch (finding.issue) {
    case CollisionIssue::dangling_object: return prefix + "references a missing node or collision system";
    case CollisionIssue::system_without_object: return prefix + "has no bhkNPCollisionObject referencing it";
    case CollisionIssue::body_out_of_range: return prefix + "references a body index outside its collision system";
    case CollisionIssue::layer_zero: return prefix + "has a static body on collision layer 0";
    case CollisionIssue::bsx_mismatch: return prefix + "has collision without the BSX Havok flag";
    case CollisionIssue::one_child_compound: return prefix + "has a single-child dynamic compound shape";
    case CollisionIssue::unsupported_shape: return prefix + "contains an unsupported Havok collision shape";
    case CollisionIssue::unread_atom: return prefix + "contains an unread constraint atom";
    case CollisionIssue::undecodable_system: return prefix + "cannot be decoded as a Havok physics system";
  }
  return prefix + "has a collision issue";
}

VerifyFaults collision_faults(const NifFile& nif) {
  VerifyFaults found;
  try {
    for (const auto& finding : lint_collision(nif)) found.add(collision_finding_text(finding));
  } catch (const std::exception& ex) {
    const std::string message = ex.what();
    found.add(message.empty() ? "collision block failed to parse" : message);
  }
  return found;
}

}

VerifyReport verify_nif(const NifFile& nif, const SidecarProbe& sidecar_readable) {
  VerifyReport report;
  report.checks.push_back({"header parses", {}});
  report.checks.push_back(verify_check("each block is listed under one parent only", parent_faults(nif)));
  report.checks.push_back(verify_check("no editor markers", editor_marker_faults(nif), true));

  VerifyFaults unread;
  const auto shapes = read_shapes_for_verify(nif, unread);
  report.checks.push_back(verify_check("shapes parse", unread));
  report.checks.push_back(verify_check("vertex descriptor matches the data", descriptor_faults(nif)));

  report.checks.push_back(shape_check("shapes have vertices and triangles", shapes, [](const Shape& shape) -> std::string {
    if (shape.verts.empty() || shape.tris.empty()) return "has no vertices or triangles";
    return {};
  }));
  report.checks.push_back(shape_check("normals match the vertex count", shapes, [](const Shape& shape) -> std::string {
    if (!shape.normals.empty() && shape.normals.size() != shape.verts.size()) {
      return "has normals that do not match its vertex count";
    }
    return {};
  }));
  report.checks.push_back(shape_check("UVs match the vertex count", shapes, [](const Shape& shape) -> std::string {
    if (!shape.uvs.empty() && shape.uvs.size() != shape.verts.size() / 3 * 2) {
      return "has UVs that do not match its vertex count";
    }
    return {};
  }));
  report.checks.push_back(shape_check("shader and skin reads are clean", shapes, [](const Shape& shape) -> std::string {
    if (!shape.warning.empty()) return "reported: " + shape.warning;
    return {};
  }));
  report.checks.push_back(verify_check("texture paths are relative", texture_path_faults(shapes)));
  for (auto& check : skin_checks(nif, shapes)) report.checks.push_back(std::move(check));
  for (auto& check : lint_checks(nif, shapes, sidecar_readable)) report.checks.push_back(std::move(check));
  report.checks.push_back(verify_check("collision blocks are valid", collision_faults(nif)));
  return report;
}

}
