#include "shape_ops_internal.hpp"
#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <initializer_list>
#include <map>
#include <numbers>
#include <numeric>
#include <utility>
#include <vector>
#include "fo4/nif/nif_write.hpp"
#include "fo4/core/error.hpp"
#include "fo4/nif/shader.hpp"
#include "fo4/material/material_pbr.hpp"
#include <cctype>
#include <exception>
#include <format>
#include <iterator>

namespace fo4::nif::shape_detail {
namespace {

constexpr float k_smooth_all_degrees = 180.0f;
constexpr float k_same_direction_cosine = 0.9999f;

std::uint32_t find_root(std::vector<std::uint32_t>& parent, std::uint32_t item) {
  while (parent[item] != item) {
    parent[item] = parent[parent[item]];
    item = parent[item];
  }
  return item;
}

void join(std::vector<std::uint32_t>& parent, std::uint32_t first, std::uint32_t second) {
  parent[find_root(parent, first)] = find_root(parent, second);
}

float angle_between(const Vec3& a, const Vec3& b) {
  const float lengths = std::sqrt(dot(a, a) * dot(b, b));
  if (lengths <= 0.0f) return 0.0f;
  return std::acos(std::clamp(dot(a, b) / lengths, -1.0f, 1.0f));
}

bool same_direction(const Vec3& a, const Vec3& b) {
  if (dot(a, a) <= 0.0f || dot(b, b) <= 0.0f) return true;
  return dot(unit(a), unit(b)) >= k_same_direction_cosine;
}

}

SmoothedNormals smooth_normals(const Mesh& mesh, float crease_degrees) {
  const auto corners = mesh.tris.size();
  const auto faces = corners / 3;
  std::map<Vec3, std::uint32_t> point_of_position;
  std::vector<std::uint32_t> point(mesh.positions.size());
  for (std::size_t v = 0; v < mesh.positions.size(); ++v) {
    const auto next = static_cast<std::uint32_t>(point_of_position.size());
    point[v] = point_of_position.try_emplace(mesh.positions[v], next).first->second;
  }

  std::vector<Vec3> face_normal(faces);
  std::vector<float> corner_angle(corners);
  for (std::size_t f = 0; f < faces; ++f) {
    const auto& p0 = mesh.positions[mesh.tris[3 * f]];
    const auto& p1 = mesh.positions[mesh.tris[3 * f + 1]];
    const auto& p2 = mesh.positions[mesh.tris[3 * f + 2]];
    const Vec3 raw = cross(sub(p1, p0), sub(p2, p0));
    if (dot(raw, raw) > 0.0f) face_normal[f] = unit(raw);
    corner_angle[3 * f] = angle_between(sub(p1, p0), sub(p2, p0));
    corner_angle[3 * f + 1] = angle_between(sub(p0, p1), sub(p2, p1));
    corner_angle[3 * f + 2] = angle_between(sub(p0, p2), sub(p1, p2));
  }

  const auto none = static_cast<std::uint32_t>(corners);
  std::vector<std::uint32_t> parent(corners);
  std::iota(parent.begin(), parent.end(), std::uint32_t{0});
  const bool smooth_all = crease_degrees >= k_smooth_all_degrees;
  if (smooth_all) {
    std::vector<std::uint32_t> first_corner(point_of_position.size(), none);
    for (std::size_t c = 0; c < corners; ++c) {
      const auto p = point[mesh.tris[c]];
      if (first_corner[p] == none) {
        first_corner[p] = static_cast<std::uint32_t>(c);
      } else {
        join(parent, first_corner[p], static_cast<std::uint32_t>(c));
      }
    }
  } else {
    const float cos_crease = std::cos(crease_degrees * std::numbers::pi_v<float> / 180.0f);
    std::map<std::pair<std::uint32_t, std::uint32_t>, std::vector<std::size_t>> faces_on_edge;
    for (std::size_t f = 0; f < faces; ++f) {
      for (std::size_t i = 0; i < 3; ++i) {
        const auto a = point[mesh.tris[3 * f + i]];
        const auto b = point[mesh.tris[3 * f + (i + 1) % 3]];
        faces_on_edge[std::pair<std::uint32_t, std::uint32_t>{std::min(a, b), std::max(a, b)}].push_back(f);
      }
    }
    const auto join_at_point = [&](std::size_t f, std::size_t g, std::uint32_t x) {
      for (std::size_t k = 0; k < 3; ++k) {
        if (point[mesh.tris[3 * f + k]] != x) continue;
        for (std::size_t m = 0; m < 3; ++m) {
          if (point[mesh.tris[3 * g + m]] == x) {
            join(parent, static_cast<std::uint32_t>(3 * f + k), static_cast<std::uint32_t>(3 * g + m));
          }
        }
      }
    };
    for (const auto& [edge, sharing] : faces_on_edge) {
      for (std::size_t i = 0; i < sharing.size(); ++i) {
        for (std::size_t j = i + 1; j < sharing.size(); ++j) {
          const auto f = sharing[i];
          const auto g = sharing[j];
          if (dot(face_normal[f], face_normal[g]) < cos_crease) continue;
          for (const auto x : {edge.first, edge.second}) join_at_point(f, g, x);
        }
      }
    }
  }

  std::vector<Vec3> cluster(corners, Vec3{});
  for (std::size_t c = 0; c < corners; ++c) {
    const auto root = find_root(parent, static_cast<std::uint32_t>(c));
    cluster[root] = add(cluster[root], scale(face_normal[c / 3], corner_angle[c]));
  }
  std::map<std::pair<std::uint32_t, std::uint32_t>, float> angle_of_group;
  for (std::size_t c = 0; c < corners; ++c) {
    angle_of_group[{mesh.tris[c], find_root(parent, static_cast<std::uint32_t>(c))}] += corner_angle[c];
  }

  SmoothedNormals result{mesh.normals, {}};
  for (auto first = angle_of_group.begin(); first != angle_of_group.end();) {
    const auto vertex = first->first.first;
    auto last = first;
    auto dominant = first;
    for (; last != angle_of_group.end() && last->first.first == vertex; ++last) {
      if (last->second > dominant->second) dominant = last;
    }
    const auto& chosen = cluster[dominant->first.second];
    for (auto group = first; group != last; ++group) {
      if (!same_direction(chosen, cluster[group->first.second])) {
        result.unhonoured.push_back(vertex);
        break;
      }
    }
    if (dot(chosen, chosen) > 0.0f) result.normals[vertex] = unit(chosen);
    first = last;
  }
  return result;
}

}

// --- material_link.cpp ---
namespace fo4::nif {
namespace {

constexpr float k_tolerance = 1e-5F;
constexpr std::string_view k_lighting_type = "BSLightingShaderProperty";
constexpr std::string_view k_effect_type = "BSEffectShaderProperty";
constexpr std::string_view k_textures_root = "textures\\";
constexpr std::string_view k_materials_root = "materials\\";

struct MaterialTexture {
  std::string_view field;
  std::size_t slot;
};

// Constraint: slots are measured on vanilla texture sets; Wrinkles, Specular, Lighting and Flow have no slot here.
constexpr MaterialTexture k_lighting_textures[] = {
    {"DiffuseTexture", 0}, {"NormalTexture", 1}, {"GlowTexture", 2}, {"GreyscaleTexture", 3},
    {"EnvmapTexture", 4},  {"SmoothSpecTexture", 7},
};
// Invariant: the F4FS layout for a version 22 BGSM; it leaves slots 4 and 7 as the file has them.
constexpr MaterialTexture k_pbr_lighting_textures[] = {
    {"DiffuseTexture", 0},    {"NormalTexture", 1},   {"GlowTexture", 2},
    {"GreyscaleTexture", 3},  {"LightingTexture", 8}, {"SpecularTexture", 9},
};
constexpr MaterialTexture k_effect_textures[] = {
    {"BaseTexture", 0}, {"GrayscaleTexture", 1}, {"EnvmapTexture", 2}, {"NormalTexture", 3}, {"EnvmapMaskTexture", 4},
};

std::string normal_path(std::string_view path) {
  std::string out(fo4::material::text(path));
  for (auto& ch : out) {
    ch = ch == '/' ? '\\' : static_cast<char>(std::tolower(static_cast<unsigned char>(ch)));
  }
  return out;
}

std::string rooted_path(std::string_view path, std::string_view root) {
  auto out = normal_path(path);
  if (!out.empty() && !out.starts_with(root)) out.insert(0, root);
  return out;
}

std::string texture_text(std::string_view path) {
  std::string out(fo4::material::text(path));
  if (out.empty()) return out;
  std::replace(out.begin(), out.end(), '/', '\\');
  if (!normal_path(out).starts_with(k_textures_root)) out.insert(0, k_textures_root);
  return out;
}

std::string color_text(const float* rgb) { return std::format("{} {} {}", rgb[0], rgb[1], rgb[2]); }

class MaterialChecks {
public:
  MaterialChecks(const fo4::material::MaterialFile& file, std::vector<MaterialMismatch>& out) : file_(file), out_(out) {}

  void number(std::string_view field, float nif) {
    const auto value = fo4::material::get_field<float>(file_, field);
    if (value && std::fabs(*value - nif) > k_tolerance) add(field, std::format("{}", nif), std::format("{}", *value));
  }

  void u8(std::string_view field, std::uint8_t nif) {
    const auto value = fo4::material::get_field<std::uint8_t>(file_, field);
    if (value && *value != nif) add(field, std::to_string(nif), std::to_string(*value));
  }

  void color(std::string_view field, const float* nif) {
    const auto value = fo4::material::get_field<fo4::material::Color3>(file_, field);
    if (!value) return;
    const float material[3]{value->r, value->g, value->b};
    for (std::size_t i = 0; i < 3; ++i) {
      if (std::fabs(material[i] - nif[i]) > k_tolerance) {
        add(field, color_text(nif), color_text(material));
        return;
      }
    }
  }

  void path(std::string_view field, std::string_view nif, std::string_view root) {
    const auto value = fo4::material::get_field<std::string>(file_, field);
    if (value && rooted_path(nif, root) != rooted_path(*value, root)) {
      add(field, std::string(nif), std::string(fo4::material::text(*value)));
    }
  }

  void root_material(std::string_view nif) {
    const auto value = fo4::material::get_field<std::string>(file_, "RootMaterialPath");
    if (!value || fo4::material::text(nif).empty() || fo4::material::text(*value).empty()) return;
    if (rooted_path(nif, k_materials_root) != rooted_path(*value, k_materials_root)) {
      add("RootMaterialPath", std::string(nif), std::string(fo4::material::text(*value)));
    }
  }

  void texture(const MaterialTexture& texture, const std::vector<std::string>& textures) {
    path(texture.field, texture.slot < textures.size() ? std::string_view(textures[texture.slot]) : std::string_view{},
         k_textures_root);
  }

private:
  void add(std::string_view field, std::string nif, std::string material) {
    out_.push_back(MaterialMismatch{std::string(field), std::move(nif), std::move(material)});
  }

  const fo4::material::MaterialFile& file_;
  std::vector<MaterialMismatch>& out_;
};

std::uint32_t shader_of(const NifFile& nif, std::uint32_t shape) {
  if (!is_shape_block_type(nif.blocks().at(shape).type)) {
    throw parse_error(nif.blocks()[shape].offset, "material link needs a shape block");
  }
  const auto ref = read_shape(nif, shape).shader_ref;
  if (ref < 0 || static_cast<std::size_t>(ref) >= nif.blocks().size()) {
    throw parse_error(nif.blocks()[shape].offset, "shape has no shader property");
  }
  const auto& type = nif.blocks()[static_cast<std::size_t>(ref)].type;
  if (type != k_lighting_type && type != k_effect_type) {
    throw parse_error(nif.blocks()[shape].offset, "shape's shader is not a lighting or effect shader");
  }
  return static_cast<std::uint32_t>(ref);
}

std::span<const MaterialTexture> lighting_textures(const material::MaterialFile& file) {
  if (file.version() >= material::k_pbr_bgsm_version) return k_pbr_lighting_textures;
  return k_lighting_textures;
}

bool formats_match(const NifFile& nif, std::uint32_t shader, const material::MaterialFile& file) {
  const bool lighting = nif.blocks()[shader].type == k_lighting_type;
  const bool bgsm = file.format == material::MaterialFormat::bgsm;
  return lighting == bgsm;
}

void compare_lighting(const NifFile& nif, std::uint32_t shader, std::span<const MaterialTexture> table,
                      MaterialChecks& check) {
  const auto fields = read_lighting_shader(nif, shader);
  check.number("UOffset", fields.uv_offset[0]);
  check.number("VOffset", fields.uv_offset[1]);
  check.number("UScale", fields.uv_scale[0]);
  check.number("VScale", fields.uv_scale[1]);
  check.number("Alpha", fields.alpha);
  check.number("RefractionPower", fields.refraction_strength);
  check.number("Smoothness", fields.smoothness);
  check.number("FresnelPower", fields.fresnel_power);
  check.number("SpecularMult", fields.specular_strength);
  check.color("SpecularColor", fields.specular_color);
  check.color("EmittanceColor", fields.emissive_color);
  check.number("EmittanceMult", fields.emissive_multiple);
  if (fields.has_env_map) check.number("EnvironmentMappingMaskScale", fields.env_map_scale);
  if (fields.has_grayscale_to_palette_scale) {
    check.number("GrayscaleToPaletteScale", fields.grayscale_to_palette_scale);
  }
  if (fields.has_root_material) check.root_material(fields.root_material);
  for (const auto& texture : table) check.texture(texture, fields.textures);
}

void compare_effect(const NifFile& nif, std::uint32_t shader, MaterialChecks& check) {
  const auto fields = read_effect_shader(nif, shader);
  check.number("UOffset", fields.uv_offset[0]);
  check.number("VOffset", fields.uv_offset[1]);
  check.number("UScale", fields.uv_scale[0]);
  check.number("VScale", fields.uv_scale[1]);
  check.color("BaseColor", fields.base_color);
  check.number("BaseColorScale", fields.base_color_scale);
  check.number("FalloffStartAngle", fields.falloff_start_angle);
  check.number("FalloffStopAngle", fields.falloff_stop_angle);
  check.number("FalloffStartOpacity", fields.falloff_start_opacity);
  check.number("FalloffStopOpacity", fields.falloff_stop_opacity);
  check.u8("EnvmapMinLOD", fields.env_map_min_lod);
  check.number("SoftDepth", fields.soft_falloff_depth);
  if (fields.offsets.env_map_scale != 0) check.number("EffectEnvironmentMappingMaskScale", fields.env_map_scale);
  for (const auto& texture : k_effect_textures) check.texture(texture, fields.textures);
}

std::vector<Edit> texture_edits(std::uint32_t shape, const fo4::material::MaterialFile& file,
                                std::span<const MaterialTexture> table, const std::vector<std::string>& textures) {
  std::vector<Edit> edits;
  for (const auto& texture : table) {
    const auto value = fo4::material::get_field<std::string>(file, texture.field);
    if (!value) continue;
    const auto current = texture.slot < textures.size() ? std::string_view(textures[texture.slot]) : std::string_view{};
    if (rooted_path(current, k_textures_root) == rooted_path(*value, k_textures_root)) continue;
    edits.push_back(Edit{shape, "tex" + std::to_string(texture.slot), texture_text(*value)});
  }
  return edits;
}

}  // namespace

std::vector<MaterialMismatch> compare_shape_material(const NifFile& nif, std::uint32_t shape,
                                                     const material::MaterialFile& file) {
  const auto shader = shader_of(nif, shape);
  if (!formats_match(nif, shader, file)) {
    const auto material_format = file.format == material::MaterialFormat::bgsm ? "BGSM" : "BGEM";
    return {MaterialMismatch{"Format", nif.blocks()[shader].type, material_format}};
  }
  const bool lighting = nif.blocks()[shader].type == k_lighting_type;
  std::vector<MaterialMismatch> mismatches;
  MaterialChecks check(file, mismatches);
  if (lighting) {
    compare_lighting(nif, shader, lighting_textures(file), check);
  } else {
    compare_effect(nif, shader, check);
  }
  return mismatches;
}

std::vector<Edit> shape_material_texture_edits(const NifFile& nif, std::uint32_t shape,
                                               const material::MaterialFile& file) {
  const auto shader = shader_of(nif, shape);
  if (!formats_match(nif, shader, file)) {
    const auto material_format = file.format == material::MaterialFormat::bgsm ? "BGSM" : "BGEM";
    throw parse_error(nif.blocks()[shape].offset,
                      std::string(material_format) + " material cannot fill a " + nif.blocks()[shader].type + " shader");
  }
  if (nif.blocks()[shader].type != k_lighting_type) {
    return texture_edits(shape, file, k_effect_textures, read_effect_shader(nif, shader).textures);
  }
  return texture_edits(shape, file, lighting_textures(file), read_lighting_shader(nif, shader).textures);
}

std::vector<std::string> missing_texture_set_slots(const NifFile& nif, std::uint32_t shape,
                                                   const material::MaterialFile& file) {
  const auto shader = shader_of(nif, shape);
  if (!formats_match(nif, shader, file) || nif.blocks()[shader].type != k_lighting_type) return {};
  const auto fields = read_lighting_shader(nif, shader);
  const auto set = fields.texture_set_ref;
  if (set >= 0 && (static_cast<std::size_t>(set) >= nif.blocks().size() ||
                   nif.blocks()[static_cast<std::size_t>(set)].type != "BSShaderTextureSet")) {
    throw parse_error(nif.blocks()[shader].offset, "shape's shader names a block that is not a texture set");
  }
  const auto table = lighting_textures(file);
  if (set >= 0 || texture_edits(shape, file, table, fields.textures).empty()) return {};
  std::vector<std::string> slots;
  for (const auto& texture : table) {
    const auto value = fo4::material::get_field<std::string>(file, texture.field);
    if (!value) continue;
    if (slots.size() <= texture.slot) slots.resize(texture.slot + 1);
    slots[texture.slot] = texture_text(*value);
  }
  return slots;
}

std::vector<std::uint32_t> shapes_using_material(const NifFile& nif, std::string_view material_path) {
  const auto wanted = normal_path(data_relative_material_path(material_path));
  std::vector<std::uint32_t> blocks;
  if (wanted.empty()) return blocks;
  for (const auto& shape : read_shapes(nif)) {
    if (normal_path(data_relative_material_path(shape.material)) == wanted) blocks.push_back(shape.block);
  }
  return blocks;
}

std::string data_relative_material_path(std::string_view material_path) {
  std::string text(material_path);
  std::replace(text.begin(), text.end(), '/', '\\');
  std::string lower = text;
  for (auto& ch : lower) ch = static_cast<char>(std::tolower(static_cast<unsigned char>(ch)));
  if (lower.starts_with("materials\\")) return text;
  if (const auto at = lower.find("\\materials\\"); at != std::string::npos) return text.substr(at + 1);
  if (const auto at = lower.rfind("\\data\\"); at != std::string::npos) return text.substr(at + 6);
  return text;
}

}  // namespace fo4::nif

// --- resolved.cpp ---
namespace fo4::material {
namespace {

constexpr std::string_view k_lighting_type = "BSLightingShaderProperty";
constexpr std::string_view k_effect_type = "BSEffectShaderProperty";
constexpr std::string_view k_alpha_type = "NiAlphaProperty";
constexpr std::string_view k_wet_suffix = "_wet.bgsm";
constexpr std::string_view k_materials_prefix = "materials/";
constexpr std::string_view k_textures_prefix = "textures/";
constexpr std::uint32_t k_last_blend_mode = 10;

struct SlotField {
  std::string_view field;
  std::size_t slot;
};

constexpr SlotField k_bgsm_slots[] = {
    {"DiffuseTexture", k_slot_diffuse}, {"NormalTexture", k_slot_normal},   {"GlowTexture", k_slot_glow},
    {"GreyscaleTexture", k_slot_greyscale}, {"EnvmapTexture", k_slot_envmap}, {"SmoothSpecTexture", k_slot_smooth_spec},
};
constexpr SlotField k_bgem_slots[] = {
    {"BaseTexture", k_slot_diffuse}, {"NormalTexture", k_slot_normal}, {"GrayscaleTexture", k_slot_greyscale},
    {"EnvmapTexture", k_slot_envmap}, {"EnvmapMaskTexture", k_slot_envmask},
};
// Invariant: the order of an effect shader's textures in nif::EffectShader, mapped to the lighting layout.
constexpr std::size_t k_effect_nif_slots[] = {k_slot_diffuse, k_slot_greyscale, k_slot_envmap, k_slot_normal, k_slot_envmask};

struct Merge {
  ResolvedMaterial& out;
  const archive::AssetResolver& assets;
  bool effect{false};
  bool emit{false};
  bool glowmap{false};
  bool hair{false};
};

float unit_alpha(float alpha) { return std::isnan(alpha) ? 1.0F : std::clamp(alpha, 0.0F, 1.0F); }

std::string_view trimmed(std::string_view raw) {
  raw = text(raw);
  while (!raw.empty() && (raw.back() == '\0' || raw.back() == ' ' || raw.back() == '\t')) raw.remove_suffix(1);
  while (!raw.empty() && (raw.front() == ' ' || raw.front() == '\t')) raw.remove_prefix(1);
  return raw;
}

bool has_name(const std::vector<std::string>& names, std::string_view name) {
  return std::ranges::find(names, name) != names.end();
}

std::string texture_path(std::string_view raw, std::vector<std::string>& warnings) {
  const auto cleaned = trimmed(raw);
  if (cleaned.empty()) return {};
  try {
    auto path = archive::normalize_asset_path(cleaned);
    if (!path.starts_with(k_textures_prefix)) path.insert(0, k_textures_prefix);
    return path;
  } catch (const archive::AssetPathError&) {
    warnings.push_back("texture path refused: " + std::string(cleaned));
    return {};
  }
}

std::string material_key(std::string_view raw) {
  const auto cleaned = trimmed(raw);
  if (cleaned.empty()) return {};
  try {
    return archive::normalize_asset_path(nif::data_relative_material_path(cleaned));
  } catch (const archive::AssetPathError&) {
    return {};
  }
}

std::string swap_key(std::string_view raw) {
  auto key = material_key(raw);
  if (key.starts_with(k_materials_prefix)) key.erase(0, k_materials_prefix.size());
  return key;
}

bool wildcard_match(std::string_view pattern, std::string_view name) {
  std::size_t p = 0;
  std::size_t n = 0;
  std::size_t star = std::string_view::npos;
  std::size_t resume = 0;
  while (n < name.size()) {
    if (p < pattern.size() && pattern[p] == '*') {
      star = p++;
      resume = n;
    } else if (p < pattern.size() && (pattern[p] == '?' || pattern[p] == name[n])) {
      ++p;
      ++n;
    } else if (star != std::string_view::npos) {
      p = star + 1;
      n = ++resume;
    } else {
      return false;
    }
  }
  return pattern.find_first_not_of('*', p) == std::string_view::npos;
}

std::optional<std::string> wildcard_replacement(std::string_view pattern, std::string_view name,
                                                std::string_view replacement) {
  if (!wildcard_match(pattern, name)) return std::nullopt;
  if (replacement.find('*') == std::string_view::npos) return std::string(replacement);
  std::string out;
  std::size_t at = 0;
  std::size_t copied = 0;
  const auto same = [](char n, char p) { return p == '?' || p == n; };
  for (std::size_t p = 0; p < pattern.size();) {
    if (pattern[p] != '*') {
      const auto literal = pattern.substr(p, pattern.find('*', p) - p);
      if (!std::ranges::equal(name.substr(at, literal.size()), literal, same)) return std::nullopt;
      at += literal.size();
      p += literal.size();
      continue;
    }
    p = std::min(pattern.find_first_not_of('*', p), pattern.size());
    const auto literal = pattern.substr(p, pattern.find('*', p) - p);
    const auto rest = name.substr(at);
    const auto hit = std::ranges::search(rest, literal, same);
    if (!literal.empty() && hit.empty()) return std::nullopt;
    const auto end = literal.empty() ? name.size() : at + static_cast<std::size_t>(hit.begin() - rest.begin());
    const auto star = replacement.find('*', copied);
    if (star != std::string_view::npos) {
      out.append(replacement.substr(copied, star - copied)).append(name.substr(at, end - at));
      copied = std::min(replacement.find_first_not_of('*', star), replacement.size());
    }
    at = end;
  }
  out.append(replacement.substr(copied));
  return out;
}

bool is_material_key(const std::string& key) { return key.ends_with(".bgsm") || key.ends_with(".bgem"); }

bool texture_exists(const Merge& m, const std::string& path) {
  try {
    return m.assets.locate(path).has_value();
  } catch (const std::exception&) {
    return false;
  }
}

void place(Merge& m, std::size_t slot, const std::string& path, bool authoritative) {
  if (path.empty()) return;
  auto& current = m.out.textures[slot];
  if (current.empty() || current == path) {
    current = path;
    return;
  }
  if (authoritative && (texture_exists(m, path) || !texture_exists(m, current))) current = path;
}

void read_lighting(const nif::NifFile& file, std::uint32_t block, Merge& m, std::string& root_material) {
  const auto shader = nif::read_lighting_shader(file, block);
  auto& out = m.out;
  for (std::size_t i = 0; i < std::min(shader.textures.size(), out.textures.size()); ++i) {
    out.textures[i] = texture_path(shader.textures[i], out.warnings);
  }
  out.uv_offset = {shader.uv_offset[0], shader.uv_offset[1]};
  out.uv_scale = {shader.uv_scale[0], shader.uv_scale[1]};
  out.emissive = {shader.emissive_color[0], shader.emissive_color[1], shader.emissive_color[2]};
  out.emissive_mult = shader.emissive_multiple;
  out.alpha = unit_alpha(shader.alpha);
  const auto flags = nif::shader_flag_names(shader.flags);
  out.two_sided = has_name(flags, "Double_Sided");
  m.emit = has_name(flags, "Own_Emit");
  m.glowmap = has_name(flags, "Glow_Map");
  m.hair = has_name(flags, "Hair");
  if (shader.has_root_material) root_material = shader.root_material;
}

void read_effect(const nif::NifFile& file, std::uint32_t block, Merge& m) {
  const auto shader = nif::read_effect_shader(file, block);
  auto& out = m.out;
  m.effect = true;
  for (std::size_t i = 0; i < std::min(shader.textures.size(), std::size(k_effect_nif_slots)); ++i) {
    out.textures[k_effect_nif_slots[i]] = texture_path(shader.textures[i], out.warnings);
  }
  out.uv_offset = {shader.uv_offset[0], shader.uv_offset[1]};
  out.uv_scale = {shader.uv_scale[0], shader.uv_scale[1]};
  out.emissive = {shader.base_color[0], shader.base_color[1], shader.base_color[2]};
  out.emissive_mult = shader.base_color_scale;
  out.alpha = unit_alpha(shader.base_color[3]);
  out.two_sided = has_name(nif::shader_flag_names(shader.flags), "Double_Sided");
}

void read_nif_side(const nif::NifFile& file, const nif::Shape& shape, Merge& m, std::string& root_material) {
  auto& out = m.out;
  const auto& blocks = file.blocks();
  try {
    if (shape.shader_ref >= 0 && static_cast<std::size_t>(shape.shader_ref) < blocks.size()) {
      const auto block = static_cast<std::uint32_t>(shape.shader_ref);
      if (blocks[block].type == k_lighting_type) {
        read_lighting(file, block, m, root_material);
      } else if (blocks[block].type == k_effect_type) {
        read_effect(file, block, m);
      } else {
        out.warnings.push_back("shader " + blocks[block].type + " is not a lighting or effect shader");
      }
    }
    if (shape.alpha_ref >= 0 && static_cast<std::size_t>(shape.alpha_ref) < blocks.size() &&
        blocks[static_cast<std::size_t>(shape.alpha_ref)].type == k_alpha_type) {
      const auto property = nif::read_alpha(file, static_cast<std::uint32_t>(shape.alpha_ref));
      out.alpha_mode = property.blend_enabled  ? AlphaMode::blend
                       : property.test_enabled ? AlphaMode::test
                                               : AlphaMode::opaque;
      out.alpha_threshold = property.threshold;
      out.alpha_test = property.test_enabled;
      out.blend_src = property.source_blend;
      out.blend_dst = property.destination_blend;
    }
  } catch (const std::exception& error) {
    out.warnings.push_back(std::string("shader not read: ") + error.what());
  }
}

std::optional<MaterialFile> load_material(const archive::AssetResolver& assets, std::string& key,
                                          std::vector<std::string>& warnings) {
  try {
    auto location = assets.locate(key);
    if (!location && !key.starts_with(k_materials_prefix)) {
      const auto rooted = std::string(k_materials_prefix) + key;
      if ((location = assets.locate(rooted))) key = rooted;
    }
    if (!location) {
      warnings.push_back("material not found: " + key);
      return std::nullopt;
    }
    return read_material_file(assets.read(*location));
  } catch (const std::exception& error) {
    warnings.push_back("material not read: " + key + " (" + error.what() + ")");
    return std::nullopt;
  }
}

nif::AlphaBlendMode blend_mode(const std::optional<std::uint32_t>& value, nif::AlphaBlendMode fallback,
                               std::vector<std::string>& warnings) {
  if (!value) return fallback;
  if (*value > k_last_blend_mode) {
    warnings.push_back("material blend factor " + std::to_string(*value) + " is not a NiAlphaProperty blend mode");
    return fallback;
  }
  return static_cast<nif::AlphaBlendMode>(*value);
}

bool header_blends(const MaterialFile& file) {
  return get_field<std::uint8_t>(file, "AlphaBlendMode0").value_or(0) != 0;
}

bool header_tests(const MaterialFile& file) { return get_field<bool>(file, "AlphaTest").value_or(false); }

void use_header_alpha(ResolvedMaterial& out, const MaterialFile& file) {
  const bool blend = header_blends(file);
  const bool test = header_tests(file);
  out.alpha_mode = blend ? AlphaMode::blend : test ? AlphaMode::test : AlphaMode::opaque;
  out.alpha_test = test;
  if (blend) {
    out.blend_src = blend_mode(get_field<std::uint32_t>(file, "AlphaBlendMode1"), out.blend_src, out.warnings);
    out.blend_dst = blend_mode(get_field<std::uint32_t>(file, "AlphaBlendMode2"), out.blend_dst, out.warnings);
  }
  if (test) out.alpha_threshold = get_field<std::uint8_t>(file, "AlphaTestRef").value_or(out.alpha_threshold);
}

void use_header_uv(ResolvedMaterial& out, const MaterialFile& file) {
  if (const auto flags = get_field<std::uint32_t>(file, "TileFlags")) out.tile_flags = *flags;
  out.uv_offset = {get_field<float>(file, "UOffset").value_or(out.uv_offset[0]),
                   get_field<float>(file, "VOffset").value_or(out.uv_offset[1])};
  out.uv_scale = {get_field<float>(file, "UScale").value_or(out.uv_scale[0]),
                  get_field<float>(file, "VScale").value_or(out.uv_scale[1])};
}

void merge_textures(Merge& m, const MaterialFile& file, std::span<const SlotField> table, bool authoritative) {
  for (const auto& entry : table) {
    if (m.effect && (entry.slot == k_slot_glow || entry.slot == k_slot_smooth_spec)) continue;
    if (const auto value = get_field<std::string>(file, entry.field)) {
      place(m, entry.slot, texture_path(*value, m.out.warnings), authoritative);
    }
  }
}

void merge_bgsm(Merge& m, const MaterialFile& file, bool own) {
  auto& out = m.out;
  merge_textures(m, file, k_bgsm_slots, own && !m.effect);
  out.two_sided = out.two_sided || get_field<bool>(file, "TwoSided").value_or(false);
  if (m.effect) {
    use_header_alpha(out, file);
    return;
  }
  const bool emit = get_field<bool>(file, "EmitEnabled").value_or(false);
  if (own) {
    m.emit = emit;
    m.glowmap = get_field<bool>(file, "Glowmap").value_or(false);
  }
  if (emit) {
    m.emit = true;
    if (const auto color = get_field<Color3>(file, "EmittanceColor")) out.emissive = *color;
    out.emissive_mult = get_field<float>(file, "EmittanceMult").value_or(out.emissive_mult);
  }
  const auto alpha = unit_alpha(get_field<float>(file, "Alpha").value_or(1.0F));
  out.alpha = own ? alpha : unit_alpha(out.alpha * alpha);
  out.smoothness = get_field<float>(file, "Smoothness").value_or(out.smoothness);
  use_header_uv(out, file);
  if (own || (out.alpha_mode == AlphaMode::opaque && (header_blends(file) || header_tests(file)))) {
    use_header_alpha(out, file);
  }
}

void merge_bgem(Merge& m, const MaterialFile& file) {
  auto& out = m.out;
  merge_textures(m, file, k_bgem_slots, false);
  out.two_sided = out.two_sided || get_field<bool>(file, "TwoSided").value_or(false);
  use_header_uv(out, file);
  const auto alpha = unit_alpha(get_field<float>(file, "Alpha").value_or(1.0F));
  if (m.effect) {
    if (const auto color = get_field<Color3>(file, "BaseColor")) out.emissive = *color;
    out.emissive_mult = get_field<float>(file, "BaseColorScale").value_or(out.emissive_mult);
    out.alpha = alpha;
    use_header_alpha(out, file);
    return;
  }
  out.alpha = unit_alpha(out.alpha * alpha);
  if (out.alpha_mode == AlphaMode::opaque && (header_blends(file) || header_tests(file))) use_header_alpha(out, file);
}

void merge_material(Merge& m, const MaterialFile& file, bool own) {
  m.out.source = file.format == MaterialFormat::bgsm ? ResolvedMaterial::Source::bgsm : ResolvedMaterial::Source::bgem;
  if (file.format == MaterialFormat::bgsm) {
    merge_bgsm(m, file, own);
  } else {
    merge_bgem(m, file);
  }
}

ResolvedMaterial resolve_named(const nif::NifFile& file, const nif::Shape& shape, const archive::AssetResolver& assets,
                               std::string_view material_name, bool* own_loaded = nullptr) {
  ResolvedMaterial out;
  out.nif_material_path = material_key(shape.material);
  Merge m{out, assets};
  std::string root_material;
  read_nif_side(file, shape, m, root_material);

  auto key = material_key(material_name);
  bool own = false;
  if (is_material_key(key)) {
    out.has_wet = key.ends_with(k_wet_suffix);
    if (const auto material = load_material(assets, key, out.warnings)) {
      out.material_path = key;
      merge_material(m, *material, true);
      own = true;
    }
  }
  auto root_key = material_key(root_material);
  if (!own && !m.effect && !root_key.empty()) {
    if (root_key.ends_with(k_wet_suffix)) {
      out.has_wet = true;
    } else if (const auto material = load_material(assets, root_key, out.warnings)) {
      out.material_path = root_key;
      merge_material(m, *material, false);
    }
  }
  out.emits = !m.hair && m.emit;
  out.has_glow = out.emits && m.glowmap && !out.textures[k_slot_glow].empty();
  out.alpha = unit_alpha(out.alpha);
  if (own_loaded) *own_loaded = own;
  return out;
}

}  // namespace

ResolvedMaterial resolve_material(const nif::NifFile& file, const nif::Shape& shape, const archive::AssetResolver& assets) {
  return resolve_named(file, shape, assets, shape.material);
}

bool apply_material_swap(ResolvedMaterial& rm, const nif::NifFile& file, const nif::Shape& shape,
                         const archive::AssetResolver& assets, const env::MaterialSubstitution& substitution) {
  return apply_material_swap(rm, file, shape, assets, std::span<const env::MaterialSubstitution>(&substitution, 1));
}

bool apply_material_swap(ResolvedMaterial& rm, const nif::NifFile& file, const nif::Shape& shape,
                         const archive::AssetResolver& assets, std::span<const env::MaterialSubstitution> substitutions) {
  auto nif_key = rm.nif_material_path;
  if (nif_key.starts_with(k_materials_prefix)) nif_key.erase(0, k_materials_prefix.size());
  const auto swap_to = [&](std::string_view replacement_name, std::optional<float> color_index) {
    const auto index = color_index ? color_index : rm.color_remapping_index;
    if (!material_key(replacement_name).empty()) {
      bool loaded = false;
      auto replacement = resolve_named(file, shape, assets, replacement_name, &loaded);
      if (!loaded) {
        rm.warnings.insert(rm.warnings.end(), replacement.warnings.begin(), replacement.warnings.end());
        return false;
      }
      rm = std::move(replacement);
    }
    rm.swapped = true;
    rm.color_remapping_index = index;
    return true;
  };
  bool exact = false;
  for (const auto& substitution : substitutions) {
    const auto original = swap_key(substitution.original_material);
    if (original.empty() || original != nif_key) continue;
    exact = true;
    if (swap_to(substitution.replacement_material.value_or(std::string_view{}), substitution.color_remapping_index)) {
      return true;
    }
  }
  if (exact || nif_key.empty()) return false;
  for (const auto& substitution : substitutions) {
    const auto pattern = swap_key(substitution.original_material);
    if (pattern.empty()) continue;
    const auto replacement = wildcard_replacement(
        pattern, nif_key, swap_key(substitution.replacement_material.value_or(std::string_view{})));
    if (!replacement) continue;
    return !replacement->empty() && swap_to(*replacement, std::nullopt);
  }
  return false;
}

}  // namespace fo4::material
