#include "write_edit_internal.hpp"
#include "fo4/nif/nif.hpp"
#include "fo4/nif/shader.hpp"
#include <cstddef>
#include <cstdint>
#include <limits>
#include <string>
#include <vector>
#include "fo4/binary/cursor.hpp"
#include "fo4/core/error.hpp"
#include "../nif_internal.hpp"
#include <array>
#include <optional>
#include <string_view>
#include <utility>

namespace fo4::nif::edit_detail {
namespace {

constexpr std::uint32_t k_shader_flags_wide = 0x45;
constexpr std::uint32_t k_fresnel_since = 130;
constexpr std::uint32_t k_since_7c = 0x7c;
constexpr std::uint32_t k_extra_textures_since = 130;
constexpr float k_byte_max = 255.0f;
constexpr float k_u16_max = 65535.0f;

void require_present(const NifFile& nif, std::uint32_t block, bool present, const std::string& key) {
  if (!present) fail(nif, block, "key '" + key + "' is not stored by this block");
}

std::uint64_t flag_mask(const NifFile& nif, const Edit& edit) {
  std::uint64_t mask = 0;
  for (const auto& name : names_value(nif, edit)) {
    std::size_t bit = 0;
    for (; bit < shader_flag_count(); ++bit) {
      const char* known = shader_flag_name(bit);
      if (known != nullptr && name == known) break;
    }
    if (bit == shader_flag_count()) fail(nif, edit.id, "key 'shaderFlags' names an unknown flag '" + name + "'");
    mask |= std::uint64_t{1} << bit;
  }
  return mask;
}

void apply_flags(const NifFile& nif, Model& model, std::uint32_t block, const Edit& edit, std::size_t offset,
                 bool wide) {
  const auto mask = flag_mask(nif, edit);
  write_word(nif, model, block, offset, static_cast<std::uint32_t>(mask));
  if (!wide) {
    if (mask >> 32U != 0) fail(nif, block, "key 'shaderFlags' names a bit above 31, which this version does not store");
    return;
  }
  write_word(nif, model, block, offset + 4, static_cast<std::uint32_t>(mask >> 32U));
}

void apply_texture_path(const NifFile& nif, Model& model, std::uint32_t block, std::size_t offset,
                        const Edit& edit, bool present) {
  require_present(nif, block, present, edit.key);
  const auto& text = text_value(nif, edit);
  check_texture_path(nif, block, text);
  set_sized_string(nif, model, block, offset, text);
}

}

void apply_lighting_edit(const NifFile& nif, Model& model, std::uint32_t block, std::uint32_t source,
                         const Edit& edit) {
  const auto shader = read_lighting_shader(nif, source);
  const auto& at = shader.offsets;
  require_present(nif, block, at.end != 0, edit.key);
  const auto version = nif.bs_version();
  if (edit.key == "name") return set_name(nif, model, block, at.name, text_value(nif, edit));
  if (edit.key == "materialClass") fail(nif, block, "key 'materialClass' is read-only");
  std::size_t slot = 0;
  if (texture_key(edit.key, slot)) {
    return write_texture_slot(nif, model, shader_texture_set(nif, model, block, source), slot,
                              text_value(nif, edit));
  }
  if (edit.key == "shaderFlags") return apply_flags(nif, model, block, edit, at.flags, version >= k_shader_flags_wide);
  if (edit.key == "rootMaterial") {
    require_present(nif, block, shader.has_root_material, edit.key);
    return set_name(nif, model, block, at.root_material, text_value(nif, edit));
  }
  if (edit.key == "textureClamp") {
    return write_word(nif, model, block, at.texture_clamp, whole_number(nif, edit, k_u16_max));
  }
  if (edit.key == "envMapSSR" || edit.key == "envMapWetnessSSR") {
    require_present(nif, block, shader.has_env_map && version > k_since_7c, edit.key);
    const auto offset = at.tail + (edit.key == "envMapSSR" ? 4 : 5);
    return write_byte(nif, model, block, offset, bool_value(nif, edit) ? 1 : 0);
  }
  if (edit.key == "rimlightPower") {
    const auto wanted = number_value(nif, edit);
    if (wanted == std::numeric_limits<float>::max()) {
      fail(nif, block, "key 'rimlightPower' cannot be set to the FLT_MAX placeholder, which adds a Backlight Power field the block does not store");
    }
    if (shader.rimlight_power == std::numeric_limits<float>::max()) {
      fail(nif, block, "key 'rimlightPower' reads the FLT_MAX placeholder, so writing it would move Backlight Power and every field after it");
    }
    return write_floats(nif, model, block, at.rimlight_power, {wanted});
  }
  if (edit.key == "backlightPower") require_present(nif, block, shader.has_backlight, edit.key);
  if (edit.key == "grayscaleToPaletteScale") {
    require_present(nif, block, shader.has_grayscale_to_palette_scale, edit.key);
  }
  if (edit.key == "fresnelPower") require_present(nif, block, version >= k_fresnel_since, edit.key);
  if (edit.key.starts_with("wetness")) require_present(nif, block, shader.has_wetness, edit.key);
  if (edit.key == "uvOffset" || edit.key == "uvScale") require_present(nif, block, at.uv != 0, edit.key);
  if (edit.key == "envMapScale") require_present(nif, block, shader.has_env_map, edit.key);
  if (edit.key == "skinTintColor" || edit.key == "skinTintAlpha") {
    require_present(nif, block, shader.has_skin_tint, edit.key);
  }
  if (edit.key == "hairTintColor") require_present(nif, block, shader.has_hair_tint, edit.key);
  if (edit.key == "sparkleParameters" || edit.key == "sparkleW") {
    require_present(nif, block, shader.has_snow, edit.key);
  }
  if (edit.key == "parallaxMaxPasses" || edit.key == "parallaxScale") {
    require_present(nif, block, shader.has_parallax_occ, edit.key);
  }
  if (edit.key.starts_with("multiLayer")) {
    require_present(nif, block, shader.has_multi_layer_parallax, edit.key);
  }
  if (edit.key == "eyeCubemapScale" || edit.key == "leftEyeCenter" || edit.key == "rightEyeCenter") {
    require_present(nif, block, shader.has_eye, edit.key);
  }
  if (apply_scalar_refs(nif, model, block, edit,
                        {{"uvOffset", at.uv, 2},
                         {"uvScale", at.uv + 8, 2},
                         {"emissiveColor", at.emissive_color, 3},
                         {"emissiveMultiple", at.emissive_multiple, 1},
                         {"alpha", at.alpha, 1},
                         {"refractionStrength", at.refraction_strength, 1},
                         {"smoothness", at.smoothness, 1},
                         {"glossiness", at.smoothness, 1},
                         {"specularColor", at.specular_color, 3},
                         {"specularStrength", at.specular_strength, 1},
                         {"subsurfaceRolloff", at.subsurface_rolloff, 1},
                         {"backlightPower", at.backlight_power, 1},
                         {"grayscaleToPaletteScale", at.grayscale_to_palette_scale, 1},
                         {"fresnelPower", at.fresnel_power, 1},
                         {"wetnessSpecScale", at.wetness, 1},
                         {"wetnessSpecPower", at.wetness + 4, 1},
                         {"wetnessMinVar", at.wetness + 8, 1},
                         {"wetnessEnvMapScale", at.wetness + 12, 1},
                         {"wetnessFresnelPower", at.wetness + 16, 1},
                         {"wetnessMetalness", at.wetness + 20, 1},
                         {"envMapScale", at.tail, 1},
                         {"skinTintColor", at.tail, 3},
                         {"skinTintAlpha", at.tail + 12, 1},
                         {"hairTintColor", at.tail, 3},
                         {"sparkleParameters", at.tail, 3},
                         {"sparkleW", at.tail + 12, 1},
                         {"parallaxMaxPasses", at.tail, 1},
                         {"parallaxScale", at.tail + 4, 1},
                         {"multiLayerThickness", at.tail, 1},
                         {"multiLayerRefractionScale", at.tail + 4, 1},
                         {"multiLayerInnerScale", at.tail + 8, 2},
                         {"multiLayerEnvMapStrength", at.tail + 16, 1},
                         {"eyeCubemapScale", at.tail, 1},
                         {"leftEyeCenter", at.tail + 4, 3},
                         {"rightEyeCenter", at.tail + 16, 3}})) {
    return;
  }
  fail(nif, block, "key '" + edit.key + "' is not supported by the NIF writer");
}

void apply_effect_edit(const NifFile& nif, Model& model, std::uint32_t block, std::uint32_t source,
                       const Edit& edit) {
  const auto shader = read_effect_shader(nif, source);
  const auto& at = shader.offsets;
  require_present(nif, block, at.end != 0, edit.key);
  const auto version = nif.bs_version();
  const bool extra_textures = version >= k_extra_textures_since;
  if (edit.key == "name") return set_name(nif, model, block, at.name, text_value(nif, edit));
  std::size_t slot = 0;
  if (texture_key(edit.key, slot)) {
    require_present(nif, block, slot < shader.textures.size(), edit.key);
    return apply_texture_path(nif, model, block, shader.texture_at[slot], edit, true);
  }
  if (edit.key == "shaderFlags") return apply_flags(nif, model, block, edit, at.flags, version >= k_shader_flags_wide);
  if (edit.key == "sourceTexture") return apply_texture_path(nif, model, block, at.source_texture, edit, true);
  if (edit.key == "greyscaleTexture") {
    return apply_texture_path(nif, model, block, shader.texture_at[1], edit, true);
  }
  if (edit.key == "envMapTexture") {
    return apply_texture_path(nif, model, block, shader.texture_at[2], edit, extra_textures);
  }
  if (edit.key == "normalTexture") {
    return apply_texture_path(nif, model, block, shader.texture_at[3], edit, extra_textures);
  }
  if (edit.key == "envMaskTexture") {
    return apply_texture_path(nif, model, block, shader.texture_at[4], edit, extra_textures);
  }
  if (edit.key == "textureClamp" || edit.key == "lightingInfluence" || edit.key == "envMapMinLOD") {
    const auto shift = edit.key == "textureClamp" ? 0 : (edit.key == "lightingInfluence" ? 1 : 2);
    return write_byte(nif, model, block, at.clamp_bytes + shift,
                      static_cast<std::uint8_t>(whole_number(nif, edit, k_byte_max)));
  }
  if (edit.key == "envMapScale") require_present(nif, block, extra_textures, edit.key);
  if (edit.key == "uvOffset" || edit.key == "uvScale") require_present(nif, block, at.uv != 0, edit.key);
  if (apply_scalar_refs(nif, model, block, edit,
                        {{"uvOffset", at.uv, 2},
                         {"uvScale", at.uv + 8, 2},
                         {"falloffStartAngle", at.falloff, 1},
                         {"falloffStopAngle", at.falloff + 4, 1},
                         {"falloffStartOpacity", at.falloff + 8, 1},
                         {"falloffStopOpacity", at.falloff + 12, 1},
                         {"baseColor", at.base_color, 3},
                         {"baseColorAlpha", at.base_color + 12, 1},
                         {"baseColorScale", at.base_color_scale, 1},
                         {"softFalloffDepth", at.soft_falloff_depth, 1},
                         {"envMapScale", at.env_map_scale, 1}})) {
    return;
  }
  fail(nif, block, "key '" + edit.key + "' is not supported by the NIF writer");
}

}

namespace fo4::nif {
namespace {


constexpr std::array<std::string_view, 64> k_shader_flag_names{
    "Specular", "Skinned", "Temp_Refraction", "Vertex_Alpha",
    "GreyscaleToPalette_Color", "GreyscaleToPalette_Alpha", "Use_Falloff", "Environment_Mapping",
    "RGB_Falloff", "Cast_Shadows", "Face", "UI_Mask_Rects",
    "Model_Space_Normals", "Non_Projective_Shadows", "Landscape", "Refraction",
    "Fire_Refraction", "Eye_Environment_Mapping", "Hair", "Screendoor_Alpha_Fade",
    "Localmap_Hide_Secret", "Skin_Tint", "Own_Emit", "Projected_UV",
    "Multiple_Textures", "Tessellate", "Decal", "Dynamic_Decal",
    "Character_Lighting", "External_Emittance", "Soft_Effect", "ZBuffer_Test",
    "ZBuffer_Write", "LOD_Landscape", "LOD_Objects", "No_Fade",
    "Double_Sided", "Vertex_Colors", "Glow_Map", "Transform_Changed",
    "Dismemberment_Meatcuff", "Tint", "Grass_Vertex_Lighting", "Grass_Uniform_Scale",
    "Grass_Fit_Slope", "Grass_Billboard", "No_LOD_Land_Blend", "Dismemberment",
    "Wireframe", "Weapon_Blood", "Hide_On_Local_Map", "Premult_Alpha",
    "VATS_Target", "Anisotropic_Lighting", "Skew_Specular_Alpha", "Menu_Screen",
    "Multi_Layer_Parallax", "Alpha_Test", "Gradient_Remap", "VATS_Target_Draw_All",
    "Pipboy_Screen", "Tree_Anim", "Effect_Lighting", "Refraction_Writes_Depth",
};

constexpr std::uint16_t k_blend_enable_bit = 1U << 0U;
constexpr std::uint16_t k_source_blend_shift = 1;
constexpr std::uint16_t k_destination_blend_shift = 5;
constexpr std::uint16_t k_test_enable_bit = 1U << 9U;
constexpr std::uint16_t k_test_function_shift = 10;
constexpr std::uint16_t k_blend_nibble = 0xFU;
constexpr std::uint16_t k_test_function_mask = 0x7U;

constexpr std::array<std::string_view, 11> k_blend_names{
    "One", "Zero", "SourceColor", "InverseSourceColor", "DestinationColor", "InverseDestinationColor",
    "SourceAlpha", "InverseSourceAlpha", "DestinationAlpha", "InverseDestinationAlpha", "SourceAlphaSaturate",
};

constexpr std::size_t k_slot_count = 6;

constexpr std::size_t k_effect_to_slot[] = {0, 2, 4, 1, 5};

constexpr std::array<std::string_view, 8> k_test_names{
    "Always", "Less", "Equal", "LessEqual", "Greater", "NotEqual", "GreaterEqual", "Never",
};

}

Shader read_shader(const NifFile& nif, std::uint32_t block) {
  const auto& info = nif.blocks().at(block);
  Shader shader;
  shader.block = block;
  if (info.type == "BSEffectShaderProperty") {
    const auto effect = read_effect_shader(nif, block);
    shader.name = effect.name;
    shader.textures.assign(k_slot_count, std::string{});
    for (std::size_t i = 0; i < effect.textures.size(); ++i) shader.textures[k_effect_to_slot[i]] = effect.textures[i];
    return shader;
  }
  if (info.type == "BSWaterShaderProperty") {
    const auto water = read_water_shader(nif, block);
    shader.type = water.water_flags;
    shader.name = water.name;
    return shader;
  }
  if (info.type == "BSSkyShaderProperty") {
    const auto sky = read_sky_shader(nif, block);
    shader.type = sky.sky_object_type;
    shader.name = sky.name;
    if (!sky.filename.empty()) shader.textures.push_back(sky.filename);
    return shader;
  }
  if (info.type != "BSLightingShaderProperty") return shader;

  auto cursor = detail::block_cursor(nif, block);
  shader.type = cursor.read_u32();
  shader.name = detail::read_string_ref(cursor, nif);
  const auto extra_count = cursor.read_u32();
  if (static_cast<std::size_t>(extra_count) > cursor.remaining() / 4) {
    throw parse_error(cursor.absolute_offset(), "extra-data list runs past the end of its block");
  }
  cursor.read_bytes(static_cast<std::size_t>(extra_count) * 4);
  cursor.read_i32();
  cursor.read_bytes(8);
  cursor.read_bytes(16);
  shader.texture_set_ref = cursor.read_i32();
  if (shader.texture_set_ref >= 0) {
    if (static_cast<std::size_t>(shader.texture_set_ref) >= nif.blocks().size()) {
      throw parse_error(cursor.absolute_offset(), "texture set reference is out of range");
    }
    shader.textures = detail::read_texture_set(nif, static_cast<std::uint32_t>(shader.texture_set_ref));
  }
  return shader;
}

const char* alpha_blend_name(AlphaBlendMode mode) noexcept {
  const auto index = static_cast<std::size_t>(mode);
  return index < k_blend_names.size() ? k_blend_names[index].data() : "Unknown";
}

const char* alpha_test_name(AlphaTestFunction function) noexcept {
  const auto index = static_cast<std::size_t>(function);
  return index < k_test_names.size() ? k_test_names[index].data() : "Unknown";
}

std::optional<AlphaBlendMode> parse_alpha_blend(std::string_view name) noexcept {
  for (std::size_t i = 0; i < k_blend_names.size(); ++i) {
    if (name == k_blend_names[i]) return static_cast<AlphaBlendMode>(i);
  }
  return std::nullopt;
}

std::optional<AlphaTestFunction> parse_alpha_test(std::string_view name) noexcept {
  for (std::size_t i = 0; i < k_test_names.size(); ++i) {
    if (name == k_test_names[i]) return static_cast<AlphaTestFunction>(i);
  }
  return std::nullopt;
}

std::size_t shader_flag_count() noexcept { return k_shader_flag_names.size(); }

const char* shader_flag_name(std::size_t bit) noexcept {
  return bit < k_shader_flag_names.size() ? k_shader_flag_names[bit].data() : nullptr;
}

std::vector<std::string> shader_flag_names(const ShaderFlags& flags) {
  std::vector<std::string> names;
  const auto value = flags.value();
  for (std::size_t bit = 0; bit < k_shader_flag_names.size(); ++bit) {
    if ((value >> bit & 1U) != 0) names.emplace_back(k_shader_flag_names[bit]);
  }
  return names;
}

AlphaProperty read_alpha(const NifFile& nif, std::uint32_t block) {
  const auto& info = nif.blocks().at(block);
  AlphaProperty alpha;
  alpha.block = block;
  if (info.type != "NiAlphaProperty") return alpha;

  auto cursor = detail::block_cursor(nif, block);
  alpha.name = detail::read_net_prefix(cursor, nif).name;
  alpha.flags_at = cursor.position();
  alpha.flags = cursor.read_u16();
  alpha.threshold_at = cursor.position();
  alpha.threshold = cursor.read_u8();
  alpha.end = cursor.position();
  const auto flags = alpha.flags;
  alpha.blend_enabled = (flags & k_blend_enable_bit) != 0;
  alpha.source_blend = static_cast<AlphaBlendMode>((flags >> k_source_blend_shift) & k_blend_nibble);
  alpha.destination_blend = static_cast<AlphaBlendMode>((flags >> k_destination_blend_shift) & k_blend_nibble);
  alpha.test_enabled = (flags & k_test_enable_bit) != 0;
  alpha.test_function = static_cast<AlphaTestFunction>((flags >> k_test_function_shift) & k_test_function_mask);
  return alpha;
}

}

namespace fo4::nif {
namespace {

constexpr std::string_view k_lighting_type = "BSLightingShaderProperty";
constexpr std::uint32_t k_shader_flags_wide = 0x45;
constexpr std::uint32_t k_uv_since = 0x2b;

constexpr std::uint32_t k_since_7c = 0x7c;
constexpr std::uint32_t k_grayscale_since = 0x79;
constexpr std::uint32_t k_wetness_since = 0x7b;
constexpr std::uint32_t k_fresnel_since = 130;
constexpr std::uint32_t k_multi_layer_fifth_since = 0x4a;

void read_triple(binary::Cursor& cursor, float (&out)[3]) {
  for (float& value : out) value = cursor.read_f32();
}

void read_quad(binary::Cursor& cursor, float (&out)[4]) {
  for (float& value : out) value = cursor.read_f32();
}


void read_tail(binary::Cursor& cursor, std::uint32_t version, LightingShader& shader) {
  const auto start = cursor.position();
  switch (static_cast<LightingMaterialType>(shader.shader_type)) {
    case LightingMaterialType::EnvMap:
      shader.has_env_map = true;
      shader.env_map_scale = cursor.read_f32();
      if (version > k_since_7c) {
        shader.env_map_ssr = cursor.read_u8();
        shader.env_map_wetness_ssr = cursor.read_u8();
      }
      break;
    case LightingMaterialType::SkinTint:
      shader.has_skin_tint = true;
      read_quad(cursor, shader.skin_tint);
      break;
    case LightingMaterialType::HairTint:
      shader.has_hair_tint = true;
      read_triple(cursor, shader.hair_tint);
      break;
    case LightingMaterialType::ParallaxOcc:
      shader.has_parallax_occ = true;
      for (float& value : shader.parallax_occ) value = cursor.read_f32();
      break;
    case LightingMaterialType::MultiLayerParallax:
      shader.has_multi_layer_parallax = true;
      for (std::size_t i = 0; i < 4; ++i) shader.multi_layer_parallax[i] = cursor.read_f32();
      shader.multi_layer_parallax[4] = version > k_multi_layer_fifth_since ? cursor.read_f32() : 0.0f;
      break;
    case LightingMaterialType::Snow:
      shader.has_snow = true;
      read_quad(cursor, shader.snow);
      break;
    case LightingMaterialType::Eye:
      shader.has_eye = true;
      shader.eye_cubemap_scale = cursor.read_f32();
      read_triple(cursor, shader.eye_left);
      read_triple(cursor, shader.eye_right);
      break;
    default:
      break;
  }
  shader.tail_bytes = cursor.position() - start;
}

}

LightingShader read_lighting_shader(const NifFile& nif, std::uint32_t block) {
  const auto& info = nif.blocks().at(block);
  LightingShader shader;
  shader.block = block;
  if (info.type != k_lighting_type) return shader;

  auto cursor = detail::block_cursor(nif, block);
  auto& at = shader.offsets;
  const auto version = nif.bs_version();

  at.shader_type = cursor.position();
  shader.shader_type = cursor.read_u32();
  at.name = cursor.position();
  shader.name = detail::read_net_prefix(cursor, nif).name;

  at.flags = cursor.position();
  shader.flags.word1 = cursor.read_u32();
  if (version >= k_shader_flags_wide) shader.flags.word2 = cursor.read_u32();
  if (version > k_uv_since) {
    at.uv = cursor.position();
    for (float& value : shader.uv_offset) value = cursor.read_f32();
    for (float& value : shader.uv_scale) value = cursor.read_f32();
  }

  at.texture_set = cursor.position();
  shader.texture_set_ref = cursor.read_i32();
  if (shader.texture_set_ref >= 0) {
    if (static_cast<std::size_t>(shader.texture_set_ref) >= nif.blocks().size()) {
      throw parse_error(cursor.absolute_offset(), "texture set reference is out of range");
    }
    shader.textures = detail::read_texture_set(nif, static_cast<std::uint32_t>(shader.texture_set_ref));
  }

  at.emissive_color = cursor.position();
  read_triple(cursor, shader.emissive_color);
  at.emissive_multiple = cursor.position();
  shader.emissive_multiple = cursor.read_f32();
  if (version > k_since_7c) {
    at.root_material = cursor.position();
    shader.root_material = detail::read_string_ref(cursor, nif);
    shader.has_root_material = true;
  }
  at.texture_clamp = cursor.position();
  shader.texture_clamp = cursor.read_u32();
  at.alpha = cursor.position();
  shader.alpha = cursor.read_f32();
  at.refraction_strength = cursor.position();
  shader.refraction_strength = cursor.read_f32();
  at.smoothness = cursor.position();
  shader.smoothness = cursor.read_f32();
  at.specular_color = cursor.position();
  read_triple(cursor, shader.specular_color);
  at.specular_strength = cursor.position();
  shader.specular_strength = cursor.read_f32();
  at.subsurface_rolloff = cursor.position();
  shader.subsurface_rolloff = cursor.read_f32();
  at.rimlight_power = cursor.position();
  shader.rimlight_power = cursor.read_f32();

  if (shader.rimlight_power == std::numeric_limits<float>::max()) {
    at.backlight_power = cursor.position();
    shader.backlight_power = cursor.read_f32();
    shader.has_backlight = true;
  }
  if (version > k_grayscale_since) {
    at.grayscale_to_palette_scale = cursor.position();
    shader.grayscale_to_palette_scale = cursor.read_f32();
    shader.has_grayscale_to_palette_scale = true;
  }
  if (version >= k_fresnel_since) {
    at.fresnel_power = cursor.position();
    shader.fresnel_power = cursor.read_f32();
  }
  if (version > k_wetness_since) {
    at.wetness = cursor.position();
    shader.wetness.spec_scale = cursor.read_f32();
    shader.wetness.spec_power = cursor.read_f32();
    shader.wetness.min_var = cursor.read_f32();
    shader.wetness.env_map_scale = cursor.read_f32();
    shader.wetness.fresnel_power = cursor.read_f32();
    shader.wetness.metalness = cursor.read_f32();
    shader.has_wetness = true;
  }

  at.tail = cursor.position();
  read_tail(cursor, version, shader);
  at.end = cursor.position();
  return shader;
}

}

namespace fo4::nif {
namespace {

constexpr std::string_view k_effect_type = "BSEffectShaderProperty";
constexpr std::uint32_t k_shader_flags_wide_effect = 0x45;
constexpr std::uint32_t k_uv_since_effect = 0x2b;
constexpr std::uint32_t k_extra_textures_since = 130;
constexpr std::size_t k_texture_slots = 5;
constexpr std::size_t k_greyscale_slot = 1;
constexpr std::size_t k_env_map_slot = 2;
constexpr std::size_t k_normal_slot = 3;
constexpr std::size_t k_env_mask_slot = 4;

std::string read_texture_slot(binary::Cursor& cursor, std::size_t& at) {
  at = cursor.position();
  return detail::read_sized_string(cursor);
}

}

EffectShader read_effect_shader(const NifFile& nif, std::uint32_t block) {
  const auto& info = nif.blocks().at(block);
  EffectShader shader;
  shader.block = block;
  if (info.type != k_effect_type) return shader;

  auto cursor = detail::block_cursor(nif, block);
  auto& at = shader.offsets;
  const auto version = nif.bs_version();

  at.name = cursor.position();
  shader.name = detail::read_net_prefix(cursor, nif).name;

  at.flags = cursor.position();
  shader.flags.word1 = cursor.read_u32();
  if (version >= k_shader_flags_wide_effect) shader.flags.word2 = cursor.read_u32();
  if (version > k_uv_since_effect) {
    at.uv = cursor.position();
    for (float& value : shader.uv_offset) value = cursor.read_f32();
    for (float& value : shader.uv_scale) value = cursor.read_f32();
  }

  shader.textures.resize(k_texture_slots);
  at.source_texture = cursor.position();
  shader.source_texture = detail::read_sized_string(cursor);
  shader.textures[0] = shader.source_texture;
  shader.texture_at[0] = at.source_texture;
  at.clamp_bytes = cursor.position();
  shader.texture_clamp = cursor.read_u8();
  shader.lighting_influence = cursor.read_u8();
  shader.env_map_min_lod = cursor.read_u8();
  shader.unused = cursor.read_u8();
  at.falloff = cursor.position();
  shader.falloff_start_angle = cursor.read_f32();
  shader.falloff_stop_angle = cursor.read_f32();
  shader.falloff_start_opacity = cursor.read_f32();
  shader.falloff_stop_opacity = cursor.read_f32();
  at.base_color = cursor.position();
  for (float& value : shader.base_color) value = cursor.read_f32();
  at.base_color_scale = cursor.position();
  shader.base_color_scale = cursor.read_f32();
  at.soft_falloff_depth = cursor.position();
  shader.soft_falloff_depth = cursor.read_f32();


  shader.textures[k_greyscale_slot] = read_texture_slot(cursor, shader.texture_at[k_greyscale_slot]);
  if (version >= k_extra_textures_since) {
    shader.textures[k_env_map_slot] = read_texture_slot(cursor, shader.texture_at[k_env_map_slot]);
    shader.textures[k_normal_slot] = read_texture_slot(cursor, shader.texture_at[k_normal_slot]);
    shader.textures[k_env_mask_slot] = read_texture_slot(cursor, shader.texture_at[k_env_mask_slot]);
    at.env_map_scale = cursor.position();
    shader.env_map_scale = cursor.read_f32();
  }
  at.end = cursor.position();
  return shader;
}

}

namespace fo4::nif {
namespace {

constexpr std::string_view k_water_type = "BSWaterShaderProperty";
constexpr std::string_view k_sky_type = "BSSkyShaderProperty";
constexpr std::uint32_t k_shader_flags_wide_water = 0x45;
constexpr std::uint32_t k_uv_since_water = 0x2b;


void read_base(binary::Cursor& cursor, std::uint32_t version, ShaderFlags& flags, float (&uv_offset)[2],
               float (&uv_scale)[2], std::size_t& flags_at, std::size_t& uv_at) {
  flags_at = cursor.position();
  flags.word1 = cursor.read_u32();
  if (version >= k_shader_flags_wide_water) flags.word2 = cursor.read_u32();
  if (version > k_uv_since_water) {
    uv_at = cursor.position();
    for (float& value : uv_offset) value = cursor.read_f32();
    for (float& value : uv_scale) value = cursor.read_f32();
  }
}

}

WaterShader read_water_shader(const NifFile& nif, std::uint32_t block) {
  const auto& info = nif.blocks().at(block);
  WaterShader shader;
  shader.block = block;
  if (info.type != k_water_type) return shader;

  auto cursor = detail::block_cursor(nif, block);
  auto& at = shader.offsets;
  const auto version = nif.bs_version();

  at.name = cursor.position();
  shader.name = detail::read_net_prefix(cursor, nif).name;
  read_base(cursor, version, shader.flags, shader.uv_offset, shader.uv_scale, at.flags, at.uv);

  at.water_flags = cursor.position();
  shader.water_flags = cursor.read_u32();
  at.end = cursor.position();
  return shader;
}

SkyShader read_sky_shader(const NifFile& nif, std::uint32_t block) {
  const auto& info = nif.blocks().at(block);
  SkyShader shader;
  shader.block = block;
  if (info.type != k_sky_type) return shader;

  auto cursor = detail::block_cursor(nif, block);
  auto& at = shader.offsets;
  const auto version = nif.bs_version();

  at.name = cursor.position();
  shader.name = detail::read_net_prefix(cursor, nif).name;
  read_base(cursor, version, shader.flags, shader.uv_offset, shader.uv_scale, at.flags, at.uv);

  at.filename = cursor.position();
  shader.filename = detail::read_sized_string(cursor);
  at.sky_object_type = cursor.position();
  shader.sky_object_type = cursor.read_u32();
  at.end = cursor.position();
  return shader;
}

}

namespace fo4::nif {
namespace {

constexpr std::array<std::string_view, 4> k_light_types{"NiPointLight", "NiAmbientLight", "NiDirectionalLight",
                                                        "NiSpotLight"};

constexpr std::size_t k_collision_ref_bytes = 4;
constexpr std::size_t k_light_colour_bytes = 40;
constexpr std::size_t k_light_attenuation_bytes = 12;

bool has_attenuation_type(std::string_view type) { return type == "NiPointLight" || type == "NiSpotLight"; }

std::array<float, 3> read_triple(binary::Cursor& cursor) {
  std::array<float, 3> out{};
  for (float& value : out) value = cursor.read_f32();
  return out;
}

bool is_light_type(std::string_view type) {
  for (const auto candidate : k_light_types) {
    if (candidate == type) return true;
  }
  return false;
}

}

std::vector<Light> read_lights(const NifFile& nif) {
  std::vector<Light> lights;
  for (std::uint32_t block = 0; block < nif.blocks().size(); ++block) {
    if (!is_light_type(nif.blocks()[block].type)) continue;
    auto cursor = detail::block_cursor(nif, block);
    const auto header = detail::read_av_header(cursor, nif);
    Light light;
    light.block = block;
    light.type = nif.blocks()[block].type;
    light.name = header.name;
    light.parent_block = nif.parent(block);
    light.flags = header.flags;
    light.local = header.transform;
    if (cursor.remaining() >= k_collision_ref_bytes + k_light_colour_bytes) {
      cursor.read_i32();
      light.has_colors = true;
      light.dimmer = cursor.read_f32();
      light.ambient_color = read_triple(cursor);
      light.diffuse_color = read_triple(cursor);
      light.specular_or_radius = read_triple(cursor);
      if (has_attenuation_type(light.type) && cursor.remaining() >= k_light_attenuation_bytes) {
        light.has_attenuation = true;
        light.attenuation = read_triple(cursor);
      }
    }
    lights.push_back(std::move(light));
  }
  return lights;
}

}
