#include "import_blocks.hpp"
#include "fo4/core/error.hpp"
#include "fo4/nif/collision/collision.hpp"
#include "fo4/nif/havok/hknp_packfile.hpp"
#include "../write/write_blocks.hpp"
#include "fo4/nif/nif_write.hpp"

#include <bit>
#include <charconv>
#include <map>
#include <system_error>

// --- import_blocks.cpp ---
namespace fo4::nif::import_detail {
constexpr float k_min_box_half_extent = 0.01f;
namespace {

using write_detail::append_int;
using write_detail::append_sized;
using write_detail::half_bits;
using write_detail::unit_byte;

constexpr std::uint32_t k_node_flags = 14;
constexpr std::uint64_t k_base_vertex_flags = 0x41B;
constexpr std::uint64_t k_colour_flag = 1U << 5U;
constexpr std::uint64_t k_skin_flag = 1U << 6U;
constexpr std::size_t k_base_stride = 28;
constexpr std::size_t k_colour_bytes = 4;
constexpr std::size_t k_skin_bytes = 12;
constexpr std::size_t k_influences = 4;
constexpr std::uint32_t k_shader_flags2 = 0x21U;
constexpr std::uint32_t k_texture_clamp = 3;
constexpr std::size_t k_texture_slots = 10;

void put_float(Bytes& out, float value) { append_int(out, std::bit_cast<std::uint32_t>(value)); }

void append_transform(Bytes& out, const Transform& xf) {
  for (const float value : xf.t) put_float(out, value);
  for (const float value : xf.r) put_float(out, value);
  put_float(out, xf.s);
}

void append_av(Bytes& out, std::int32_t name, const std::vector<std::int32_t>& extras, const Transform& xf,
               std::int32_t collision) {
  append_int(out, name);
  append_int(out, static_cast<std::uint32_t>(extras.size()));
  for (const auto extra : extras) append_int(out, extra);
  append_int(out, std::int32_t{-1});
  append_int(out, k_node_flags);
  append_transform(out, xf);
  append_int(out, collision);
}

void append_vertex(Bytes& out, const Mesh& mesh, std::size_t v) {
  for (const float value : mesh.positions[v]) put_float(out, value);
  put_float(out, mesh.bitangents[v][0]);
  append_int(out, half_bits(mesh.uvs[v][0]));
  append_int(out, half_bits(mesh.uvs[v][1]));
  for (const float value : mesh.normals[v]) out.push_back(std::byte{unit_byte(value)});
  out.push_back(std::byte{unit_byte(mesh.bitangents[v][1])});
  for (const float value : mesh.tangents[v]) out.push_back(std::byte{unit_byte(value)});
  out.push_back(std::byte{unit_byte(mesh.bitangents[v][2])});
}

std::uint8_t colour_byte(float value) {
  return static_cast<std::uint8_t>(std::lround(std::clamp(value, 0.0f, 1.0f) * 255.0f));
}

std::uint64_t descriptor_offsets(bool colours, bool skinned, std::size_t stride) {
  std::uint64_t word = (std::uint64_t{4} << 8U) | (std::uint64_t{5} << 16U) | (std::uint64_t{6} << 20U) |
                       static_cast<std::uint64_t>(stride / 4U);
  if (colours) word |= std::uint64_t{7} << 24U;
  if (skinned) word |= (colours ? std::uint64_t{8} : std::uint64_t{7}) << 28U;
  return word;
}

}

Bytes ni_node(const Transform& xf, std::int32_t name, const std::vector<std::int32_t>& extras,
              const std::vector<std::int32_t>& children, std::int32_t collision) {
  return write_detail::ni_node(xf, name, extras, children, collision);
}

Bytes shape_block(const Mesh& mesh, std::int32_t name, std::int32_t skin_ref, std::int32_t shader_ref) {
  const bool colours = !mesh.colours.empty();
  const bool skinned = !mesh.bones.empty();
  Bytes out;
  append_av(out, name, {}, Transform{}, -1);
  for (const float value : bounding_sphere(mesh.positions)) put_float(out, value);
  append_int(out, skin_ref);
  append_int(out, shader_ref);
  append_int(out, std::int32_t{-1});
  const auto vertex_count = mesh.positions.size();
  const std::size_t stride = k_base_stride + (colours ? k_colour_bytes : 0) + (skinned ? k_skin_bytes : 0);
  const std::uint64_t flags = k_base_vertex_flags | (colours ? k_colour_flag : 0) | (skinned ? k_skin_flag : 0);
  append_int(out, (flags << 44U) | descriptor_offsets(colours, skinned, stride));
  append_int(out, static_cast<std::uint32_t>(mesh.tris.size() / 3));
  append_int(out, static_cast<std::uint16_t>(vertex_count));
  append_int(out, static_cast<std::uint32_t>(vertex_count * stride + mesh.tris.size() * 2));
  for (std::size_t v = 0; v < vertex_count; ++v) {
    append_vertex(out, mesh, v);
    if (colours) {
      for (const float channel : mesh.colours[v]) out.push_back(std::byte{colour_byte(channel)});
    }
    if (skinned) {
      for (const float weight : mesh.weights[v]) append_int(out, half_bits(weight));
      for (const auto index : mesh.bones[v]) out.push_back(std::byte{index});
    }
  }
  for (const auto index : mesh.tris) append_int(out, static_cast<std::uint16_t>(index));
  return out;
}

Bytes shader_block(std::int32_t name, std::int32_t texture_set, std::uint32_t flags1) {
  Bytes out;
  append_int(out, std::uint32_t{0});
  append_int(out, name);
  append_int(out, std::uint32_t{0});
  append_int(out, std::int32_t{-1});
  append_int(out, flags1);
  append_int(out, k_shader_flags2);
  for (const float value : {0.0f, 0.0f, 1.0f, 1.0f}) put_float(out, value);
  append_int(out, texture_set);
  for (const float value : {0.0f, 0.0f, 0.0f, 1.0f}) put_float(out, value);
  append_int(out, std::int32_t{-1});
  append_int(out, k_texture_clamp);
  for (const float value : {1.0f, 0.0f, 1.0f, 1.0f, 1.0f, 1.0f, 1.0f, 0.0f, std::numeric_limits<float>::max(), 0.0f,
                            1.0f, 5.0f}) {
    put_float(out, value);
  }
  for (int i = 0; i < 6; ++i) put_float(out, -1.0f);
  return out;
}

Bytes texture_set_block(std::string_view diffuse, std::string_view normal) {
  std::array<std::string_view, k_texture_slots> slots{};
  slots[0] = diffuse;
  slots[1] = normal;
  Bytes out;
  append_int(out, static_cast<std::uint32_t>(slots.size()));
  for (const auto slot : slots) append_sized(out, slot);
  return out;
}

Bytes bsx_block(std::int32_t name, std::uint32_t flags) {
  return write_detail::bsx_block(name, flags);
}

Bytes skin_instance_block(std::int32_t skeleton_root, std::int32_t data, const std::vector<std::int32_t>& bones) {
  Bytes out;
  append_int(out, skeleton_root);
  append_int(out, data);
  append_int(out, static_cast<std::uint32_t>(bones.size()));
  for (const auto bone : bones) append_int(out, bone);
  append_int(out, std::uint32_t{0});
  return out;
}

Bytes bone_data_block(const Mesh& mesh, const std::vector<Transform>& binds) {
  Bytes out;
  append_int(out, static_cast<std::uint32_t>(binds.size()));
  for (std::size_t bone = 0; bone < binds.size(); ++bone) {
    std::vector<Vec3> influenced;
    for (std::size_t v = 0; v < mesh.bones.size(); ++v) {
      for (std::size_t k = 0; k < k_influences; ++k) {
        if (static_cast<std::size_t>(mesh.bones[v][k]) == bone && mesh.weights[v][k] > 0.0f) {
          influenced.push_back(mesh.positions[v]);
        }
      }
    }
    for (const float value : bounding_sphere(influenced)) put_float(out, value);
    for (const float value : binds[bone].r) put_float(out, value);
    for (const float value : binds[bone].t) put_float(out, value);
    put_float(out, binds[bone].s);
  }
  return out;
}

Bytes collision_object_block(std::int32_t physics_block) {
  return write_detail::collision_object_block(physics_block);
}

Bytes physics_system_block(const Bytes& packfile) {
  return write_detail::physics_system_block(packfile);
}

std::array<Vec3, 2> bounds_of(const std::vector<Vec3>& positions) {
  std::array<Vec3, 2> bounds{};
  if (positions.empty()) return bounds;
  bounds[0] = positions.front();
  bounds[1] = positions.front();
  for (const auto& p : positions) {
    for (std::size_t k = 0; k < 3; ++k) {
      bounds[0][k] = std::min(bounds[0][k], p[k]);
      bounds[1][k] = std::max(bounds[1][k], p[k]);
    }
  }
  return bounds;
}

Bytes box_packfile(const std::array<Vec3, 2>& bounds) {
  Vec3 center{};
  Vec3 half{};
  for (std::size_t k = 0; k < 3; ++k) {
    center[k] = (bounds[0][k] + bounds[1][k]) / 2.0f / k_hknp_game_units_per_metre;
    half[k] = std::max((bounds[1][k] - bounds[0][k]) / 2.0f / k_hknp_game_units_per_metre, k_min_box_half_extent);
  }
  return write_hknp_packfile(author_hknp_static_body(make_hknp_box(center, half, k_box_material_crc), {}));
}

void validate_import_collision(const ImportOptions& options) {
  const bool box = options.box_collision;
  const bool hull = options.hull_collision;
  const bool mesh_choice = options.mesh_collision;
  const bool collision = box || hull || mesh_choice;
  if ((box ? 1 : 0) + (hull ? 1 : 0) + (mesh_choice ? 1 : 0) > 1) {
    throw std::invalid_argument("choose one collision shape, box, hull or mesh");
  }
  if (!std::isfinite(options.body_mass) || options.body_mass < 0.0f) {
    throw std::invalid_argument("body mass must be a finite number of kilograms, and 0 keeps the body static");
  }
  if (options.body_mass > 0.0f && !collision) {
    throw std::invalid_argument("a body mass needs a collision choice to carry it");
  }
  if (options.body_mass > 0.0f && mesh_choice) {
    throw std::invalid_argument("a mesh collision is static only; a body mass needs a box or hull");
  }
}

Bytes collision_packfile(const std::vector<Vec3>& positions, const std::vector<std::uint32_t>& tris,
                         const std::array<Vec3, 2>& bounds, const ImportOptions& options) {
  HknpSystemBody body;
  if (options.hull_collision) {
    std::vector<HknpVec3> points;
    points.reserve(positions.size());
    for (const auto& p : positions) {
      points.push_back({p[0] / k_hknp_game_units_per_metre, p[1] / k_hknp_game_units_per_metre,
                        p[2] / k_hknp_game_units_per_metre});
    }
    std::vector<HknpTriangle> triangles;
    triangles.reserve(tris.size() / 3);
    for (std::size_t t = 0; t + 2 < tris.size(); t += 3) {
      triangles.push_back({tris[t], tris[t + 1], tris[t + 2]});
    }
    body.shape = make_hknp_hull(points, triangles, k_box_material_crc, &body.inertia_orientation);
  } else if (options.mesh_collision) {
    HknpShape shape;
    shape.kind = HknpShapeKind::compressed_mesh;
    shape.class_name = "hknpCompressedMeshShape";
    shape.material_crc = k_box_material_crc;
    for (const auto& p : positions) {
      shape.mesh_vertices.push_back({p[0] / k_hknp_game_units_per_metre, p[1] / k_hknp_game_units_per_metre,
                                     p[2] / k_hknp_game_units_per_metre});
    }
    for (std::size_t t = 0; t + 2 < tris.size(); t += 3) {
      HknpMeshTriangle triangle;
      triangle.indices = {tris[t], tris[t + 1], tris[t + 2], 0U};
      triangle.material_crc = k_box_material_crc;
      shape.mesh_triangles.push_back(triangle);
    }
    body.shape = std::move(shape);
  } else {
    Vec3 center{};
    Vec3 half{};
    for (std::size_t k = 0; k < 3; ++k) {
      center[k] = (bounds[0][k] + bounds[1][k]) / 2.0f / k_hknp_game_units_per_metre;
      half[k] = std::max((bounds[1][k] - bounds[0][k]) / 2.0f / k_hknp_game_units_per_metre, k_min_box_half_extent);
    }
    body.shape = make_hknp_box(center, half, k_box_material_crc);
  }
  body.mass = options.body_mass;
  return write_hknp_packfile(author_hknp_system({body}));
}

bool reads_one_box_body(const NifFile& nif) {
  const auto blobs = read_collision_blobs(nif);
  if (blobs.size() != 1U) return false;
  try {
    return decode_hknp_system(read_hknp_packfile(blobs[0].bytes)).bodies.size() == 1U;
  } catch (const fo4::parse_error&) {
    return false;
  }
}

}

// --- import_build.cpp ---
namespace fo4::nif {
namespace {

using import_detail::Mesh;
using import_detail::Vec3;
using write_detail::Bytes;

constexpr std::uint32_t k_shader_flags1 = 0x80400201U;
constexpr std::size_t k_max_vertices = 65535;
constexpr std::int32_t k_shape_block = 1;
constexpr std::int32_t k_shader_block = 2;
constexpr std::int32_t k_texture_set_block = 3;
constexpr std::int32_t k_bsx_block = 4;
constexpr std::int32_t k_collision_object_block = 5;
constexpr std::int32_t k_physics_system_block = 6;
constexpr std::uint32_t k_collision_bsx_flags = 130;

Bytes root_block(std::int32_t name, std::int32_t collision) {
  return import_detail::ni_node(Transform{}, name, {k_bsx_block}, {k_shape_block}, collision);
}

Bytes shape_block(const Mesh& mesh, std::int32_t name) {
  return import_detail::shape_block(mesh, name, -1, k_shader_block);
}

Bytes shader_block(std::int32_t name, std::int32_t texture_set) {
  return import_detail::shader_block(name, texture_set, k_shader_flags1);
}

Bytes texture_set_block(const ImportOptions& options) {
  return import_detail::texture_set_block(options.tex_diffuse, options.tex_normal);
}

Bytes bsx_block(std::int32_t name, std::uint32_t flags) {
  return import_detail::bsx_block(name, flags);
}

Bytes collision_object_block() {
  return import_detail::collision_object_block(k_physics_system_block);
}

Bytes physics_system_block(const Bytes& packfile) {
  return import_detail::physics_system_block(packfile);
}

bool reads_one_collision_body(const NifFile& nif) {
  const auto blobs = read_collision_blobs(nif);
  if (blobs.size() != 1U) return false;
  try {
    return decode_hknp_system(read_hknp_packfile(blobs[0].bytes)).bodies.size() == 1U;
  } catch (const fo4::parse_error&) {
    return false;
  }
}

}

std::vector<std::byte> import_obj(std::string_view obj_text, const ImportOptions& options) {
  import_detail::validate_import_collision(options);
  const bool collision = options.box_collision || options.hull_collision || options.mesh_collision;
  const auto mesh = import_detail::read_obj(obj_text, options.from_blender);
  if (mesh.positions.size() > k_max_vertices) {
    throw std::runtime_error("OBJ has " + std::to_string(mesh.positions.size()) +
                             " unique vertices; a NIF shape holds at most 65535");
  }

  write_detail::Model model;
  model.banner = "Gamebryo File Format, Version 20.2.0.7";
  model.version = k_nif_version;
  model.user_version = k_nif_user_version;
  model.bs_version = k_nif_bs_version;
  model.export_strings.assign(4, std::string{});
  model.block_types = {"NiNode", "BSTriShape", "BSLightingShaderProperty", "BSShaderTextureSet", "BSXFlags"};
  model.block_type_index = {0, 1, 2, 3, 4};
  if (collision) {
    model.block_types.push_back("bhkNPCollisionObject");
    model.block_types.push_back("bhkPhysicsSystem");
    model.block_type_index.push_back(5);
    model.block_type_index.push_back(6);
  }
  model.roots = {0};

  const auto root_name = write_detail::intern_string(model, "Scene Root");
  const auto shape_name = write_detail::intern_string(model, mesh.name);
  const auto material = write_detail::intern_string(model, options.material);
  const auto bsx_name = write_detail::intern_string(model, "BSX");
  model.blocks = {root_block(root_name, collision ? k_collision_object_block : -1), shape_block(mesh, shape_name),
                  shader_block(material, k_texture_set_block), texture_set_block(options),
                  bsx_block(bsx_name, collision ? k_collision_bsx_flags : 0U)};
  if (collision) {
    model.blocks.push_back(collision_object_block());
    model.blocks.push_back(physics_system_block(
        import_detail::collision_packfile(mesh.positions, mesh.tris, import_detail::bounds_of(mesh.positions), options)));
  }
  for (const auto& text : model.strings) {
    model.max_string_length = std::max(model.max_string_length, static_cast<std::uint32_t>(text.size()));
  }

  auto bytes = write_detail::serialize(model);
  const auto nif = read_nif(bytes);
  const auto shapes = read_shapes(nif);
  if (shapes.size() != 1U || !shapes[0].warning.empty() || shapes[0].verts.size() != 3 * mesh.positions.size() ||
      shapes[0].tris.size() != mesh.tris.size() || (collision && !reads_one_collision_body(nif))) {
    throw std::runtime_error("internal error: the written NIF does not read back as one clean shape");
  }
  return bytes;
}

}

// --- import_obj.cpp ---
namespace fo4::nif::import_detail {
namespace {

constexpr float k_half_max = 65504.0f;
constexpr float k_degenerate_uv = 1e-12f;
constexpr std::string_view k_blanks = " \t\r";

struct Corner {
  std::int64_t position{-1};
  std::int64_t uv{-1};
  std::int64_t normal{-1};
};

struct Parsed {
  std::string name;
  std::vector<Vec3> positions;
  std::vector<Vec3> normals;
  std::vector<Vec2> uvs;
  std::vector<std::vector<Corner>> faces;
};

[[noreturn]] void fail(std::size_t line, const std::string& message) {
  throw std::runtime_error("OBJ line " + std::to_string(line) + ": " + message);
}

Vec3 add(const Vec3& a, const Vec3& b) { return {a[0] + b[0], a[1] + b[1], a[2] + b[2]}; }
Vec3 sub(const Vec3& a, const Vec3& b) { return {a[0] - b[0], a[1] - b[1], a[2] - b[2]}; }
Vec3 scale(const Vec3& a, float factor) { return {a[0] * factor, a[1] * factor, a[2] * factor}; }
float dot(const Vec3& a, const Vec3& b) { return a[0] * b[0] + a[1] * b[1] + a[2] * b[2]; }
Vec3 cross(const Vec3& a, const Vec3& b) {
  return {a[1] * b[2] - a[2] * b[1], a[2] * b[0] - a[0] * b[2], a[0] * b[1] - a[1] * b[0]};
}
Vec3 unit(const Vec3& a) { return scale(a, 1.0f / std::sqrt(dot(a, a))); }
Vec3 drop_along(const Vec3& v, const Vec3& axis) { return sub(v, scale(axis, dot(axis, v))); }
Vec3 perpendicular(const Vec3& normal) {
  return unit(cross(normal, std::fabs(normal[0]) < 0.9f ? Vec3{1.0f, 0.0f, 0.0f} : Vec3{0.0f, 1.0f, 0.0f}));
}

std::vector<std::string_view> fields_of(std::string_view line) {
  std::vector<std::string_view> fields;
  std::size_t pos = line.find_first_not_of(k_blanks);
  while (pos != std::string_view::npos) {
    const auto end = line.find_first_of(k_blanks, pos);
    fields.push_back(line.substr(pos, end - pos));
    pos = end == std::string_view::npos ? end : line.find_first_not_of(k_blanks, end);
  }
  return fields;
}

float parse_float(std::string_view text, std::size_t line) {
  if (text.size() > 1 && text.front() == '+' && text[1] != '-') text.remove_prefix(1);
  float value = 0.0f;
  const char* last = text.data() + text.size();
  const auto [end, ec] = std::from_chars(text.data(), last, value);
  if (ec != std::errc{} || end != last || !std::isfinite(value)) {
    fail(line, "'" + std::string(text) + "' is not a finite number");
  }
  return value;
}

std::int64_t parse_index(std::string_view text, std::size_t count, std::string_view kind, std::size_t line) {
  std::int64_t value = 0;
  const char* last = text.data() + text.size();
  const auto [end, ec] = std::from_chars(text.data(), last, value);
  const auto total = static_cast<std::int64_t>(count);
  if (ec != std::errc{} || end != last || value == 0 || value > total || value < -total) {
    fail(line, std::string(kind) + " index '" + std::string(text) + "' is out of range (" + std::to_string(count) +
                   " defined)");
  }
  return value > 0 ? value - 1 : total + value;
}

Corner parse_corner(std::string_view token, const Parsed& parsed, std::size_t line) {
  constexpr auto npos = std::string_view::npos;
  const auto first = token.find('/');
  const auto second = first == npos ? npos : token.find('/', first + 1);
  Corner corner;
  corner.position = parse_index(token.substr(0, first), parsed.positions.size(), "vertex", line);
  if (first == npos) return corner;
  const auto uv_text = token.substr(first + 1, second == npos ? npos : second - first - 1);
  if (!uv_text.empty()) corner.uv = parse_index(uv_text, parsed.uvs.size(), "texture", line);
  if (second != npos && second + 1 < token.size()) {
    corner.normal = parse_index(token.substr(second + 1), parsed.normals.size(), "normal", line);
  }
  return corner;
}

Vec3 read_vec3(const std::vector<std::string_view>& fields, std::size_t line) {
  if (fields.size() < 4) fail(line, std::string(fields[0]) + " needs three numbers");
  return {parse_float(fields[1], line), parse_float(fields[2], line), parse_float(fields[3], line)};
}

Vec3 axis_map(const Vec3& p, bool from_blender) { return from_blender ? Vec3{p[0], -p[2], p[1]} : p; }

Parsed parse(std::string_view text, bool from_blender) {
  Parsed parsed;
  if (text.starts_with("\xEF\xBB\xBF")) text.remove_prefix(3);
  std::size_t start = 0;
  for (std::size_t line = 1; start < text.size(); ++line) {
    const auto end = std::min(text.find('\n', start), text.size());
    const auto fields = fields_of(text.substr(start, end - start));
    start = end + 1;
    if (fields.empty() || fields[0].front() == '#') continue;
    const auto keyword = fields[0];
    if (keyword == "v") {
      parsed.positions.push_back(axis_map(read_vec3(fields, line), from_blender));
    } else if (keyword == "vn") {
      const auto normal = read_vec3(fields, line);
      if (dot(normal, normal) == 0.0f) fail(line, "normal has zero length");
      parsed.normals.push_back(unit(axis_map(normal, from_blender)));
    } else if (keyword == "vt") {
      if (fields.size() < 2) fail(line, "vt needs a number");
      const float v = fields.size() > 2 ? parse_float(fields[2], line) : 0.0f;
      const Vec2 uv{parse_float(fields[1], line), 1.0f - v};
      if (std::fabs(uv[0]) > k_half_max || std::fabs(uv[1]) > k_half_max) {
        fail(line, "texture coordinate is outside the half-float range");
      }
      parsed.uvs.push_back(uv);
    } else if (keyword == "f") {
      if (fields.size() < 4) fail(line, "face needs at least three vertices");
      std::vector<Corner> corners;
      for (std::size_t i = 1; i < fields.size(); ++i) corners.push_back(parse_corner(fields[i], parsed, line));
      parsed.faces.push_back(std::move(corners));
    } else if ((keyword == "o" || keyword == "g") && parsed.name.empty() && fields.size() > 1) {
      parsed.name = std::string(fields[1]);
    }
  }
  return parsed;
}

std::vector<Vec3> compute_obj_normals(const Parsed& parsed) {
  std::vector<Vec3> sums(parsed.positions.size());
  for (const auto& face : parsed.faces) {
    for (std::size_t i = 1; i + 1 < face.size(); ++i) {
      const std::array<std::size_t, 3> corners{static_cast<std::size_t>(face[0].position),
                                               static_cast<std::size_t>(face[i].position),
                                               static_cast<std::size_t>(face[i + 1].position)};
      const Vec3 area = cross(sub(parsed.positions[corners[1]], parsed.positions[corners[0]]),
                              sub(parsed.positions[corners[2]], parsed.positions[corners[0]]));
      for (const auto index : corners) sums[index] = add(sums[index], area);
    }
  }
  for (auto& normal : sums) normal = dot(normal, normal) > 0.0f ? unit(normal) : Vec3{0.0f, 0.0f, 1.0f};
  return sums;
}
}

void add_tangent_frame(Mesh& mesh) {
  std::vector<Vec3> tangent_sums(mesh.positions.size());
  std::vector<Vec3> bitangent_sums(mesh.positions.size());
  for (std::size_t t = 0; t < mesh.tris.size(); t += 3) {
    const std::array<std::size_t, 3> corners{mesh.tris[t], mesh.tris[t + 1], mesh.tris[t + 2]};
    const Vec3 edge1 = sub(mesh.positions[corners[1]], mesh.positions[corners[0]]);
    const Vec3 edge2 = sub(mesh.positions[corners[2]], mesh.positions[corners[0]]);
    const float du1 = mesh.uvs[corners[1]][0] - mesh.uvs[corners[0]][0];
    const float dv1 = mesh.uvs[corners[1]][1] - mesh.uvs[corners[0]][1];
    const float du2 = mesh.uvs[corners[2]][0] - mesh.uvs[corners[0]][0];
    const float dv2 = mesh.uvs[corners[2]][1] - mesh.uvs[corners[0]][1];
    const float determinant = du1 * dv2 - du2 * dv1;
    if (std::fabs(determinant) < k_degenerate_uv) continue;
    const Vec3 tangent = scale(sub(scale(edge2, du1), scale(edge1, du2)), 1.0f / determinant);
    const Vec3 bitangent = scale(sub(scale(edge1, dv2), scale(edge2, dv1)), 1.0f / determinant);
    for (const auto index : corners) {
      tangent_sums[index] = add(tangent_sums[index], tangent);
      bitangent_sums[index] = add(bitangent_sums[index], bitangent);
    }
  }
  for (std::size_t v = 0; v < mesh.positions.size(); ++v) {
    const Vec3& normal = mesh.normals[v];
    const Vec3 along = drop_along(tangent_sums[v], normal);
    const Vec3 along_u = drop_along(bitangent_sums[v], normal);
    const Vec3 square = cross(normal, along_u);
    if (dot(along_u, along_u) > 0.0f && dot(square, square) > 0.0f) {
      const Vec3 bitangent = unit(along_u);
      const float side = dot(bitangent, cross(normal, along)) < 0.0f ? 1.0f : -1.0f;
      mesh.tangents.push_back(scale(unit(square), side));
      mesh.bitangents.push_back(bitangent);
      continue;
    }
    const Vec3 tangent = dot(along, along) > 0.0f ? unit(along) : perpendicular(normal);
    const Vec3 across = drop_along(drop_along(bitangent_sums[v], normal), tangent);
    mesh.tangents.push_back(tangent);
    mesh.bitangents.push_back(dot(across, across) > 0.0f ? unit(across) : cross(normal, tangent));
  }
}

Mesh read_obj(std::string_view text, bool from_blender) {
  const auto parsed = parse(text, from_blender);
  if (parsed.faces.empty()) throw std::runtime_error("OBJ has no faces to import");
  const auto smooth = compute_obj_normals(parsed);
  Mesh mesh;
  mesh.name = parsed.name;
  std::map<std::array<std::int64_t, 3>, std::uint32_t> unique;
  const auto vertex_for = [&](const Corner& corner) {
    const std::array<std::int64_t, 3> key{corner.position, corner.uv, corner.normal};
    const auto [slot, inserted] = unique.try_emplace(key, static_cast<std::uint32_t>(unique.size()));
    if (inserted) {
      const auto position = static_cast<std::size_t>(corner.position);
      mesh.positions.push_back(parsed.positions[position]);
      mesh.normals.push_back(corner.normal >= 0 ? parsed.normals[static_cast<std::size_t>(corner.normal)]
                                                : smooth[position]);
      mesh.uvs.push_back(corner.uv >= 0 ? parsed.uvs[static_cast<std::size_t>(corner.uv)] : Vec2{0.0f, 0.0f});
    }
    return slot->second;
  };
  for (const auto& face : parsed.faces) {
    for (std::size_t i = 1; i + 1 < face.size(); ++i) {
      for (const auto index : {vertex_for(face[0]), vertex_for(face[i]), vertex_for(face[i + 1])}) {
        mesh.tris.push_back(index);
      }
    }
  }
  add_tangent_frame(mesh);
  for (const auto* frame : {&mesh.normals, &mesh.tangents, &mesh.bitangents}) {
    for (const auto& axis : *frame) {
      if (!std::isfinite(dot(axis, axis))) {
        throw std::runtime_error("OBJ coordinates are too large to build a tangent frame");
      }
    }
  }
  return mesh;
}

std::array<float, 4> bounding_sphere(const std::vector<Vec3>& positions) {
  if (positions.empty()) return {0.0f, 0.0f, 0.0f, 0.0f};
  std::array<float, 3> center{};
  const auto count = static_cast<float>(positions.size());
  for (const auto& p : positions) {
    for (std::size_t k = 0; k < 3; ++k) center[k] += p[k] / count;
  }
  float radius_sq = 0.0f;
  for (const auto& p : positions) {
    float distance_sq = 0.0f;
    for (std::size_t k = 0; k < 3; ++k) distance_sq += (p[k] - center[k]) * (p[k] - center[k]);
    radius_sq = std::max(radius_sq, distance_sq);
  }
  return {center[0], center[1], center[2], std::sqrt(radius_sq)};
}

}
