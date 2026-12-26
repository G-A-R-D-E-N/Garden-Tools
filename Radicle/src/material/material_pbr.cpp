#include "fo4/material/material_pbr.hpp"

#include <algorithm>
#include <cctype>
#include <utility>

namespace fo4::material {
namespace {

constexpr std::uint32_t k_source_bgsm_version = 2;
constexpr std::uint32_t k_first_pbr_version = 20;

std::unexpected<MaterialOpError> refuse(std::string code, std::string message) {
  return std::unexpected(MaterialOpError{std::move(code), std::move(message)});
}

std::string lowered(std::string_view path) {
  std::string out(path);
  for (auto& ch : out) {
    ch = ch == '\\' ? '/' : static_cast<char>(std::tolower(static_cast<unsigned char>(ch)));
  }
  return out;
}

std::string string_of(const MaterialFile& file, std::string_view name) {
  const auto value = get_field<std::string>(file, name).value_or(std::string{});
  return std::string(text(value));
}

bool flag_of(const MaterialFile& file, std::string_view name) { return get_field<bool>(file, name).value_or(false); }

void put(MaterialFile& file, std::string_view name, FieldValue value) {
  if (auto* field = find_field(file, name)) {
    field->value = std::move(value);
    return;
  }
  file.fields.push_back(MaterialField{std::string(name), std::move(value)});
}

void put_flag(MaterialFile& file, std::string_view name, bool value) {
  put(file, name, FieldValue{RawBool{static_cast<std::uint8_t>(value ? 1 : 0)}});
}

void put_string(MaterialFile& file, std::string_view name, std::string_view value) {
  std::string stored(value);
  stored.push_back('\0');
  put(file, name, FieldValue{std::move(stored)});
}

}  // namespace

std::expected<PbrSurface, MaterialOpError> pbr_surface(const MaterialFile& source, std::string_view data_path) {
  if (source.format != MaterialFormat::bgsm) return refuse("not_bgsm", "not a BGSM material");
  if (source.version() >= k_first_pbr_version) {
    return refuse("already_pbr", "already version " + std::to_string(source.version()));
  }
  if (source.version() != k_source_bgsm_version) {
    return refuse("unsupported_version", "only a version 2 BGSM can be upgraded");
  }
  if (flag_of(source, "SkinTint") || flag_of(source, "Facegen") || flag_of(source, "Hair")) {
    return refuse("skin", "skin and hair materials are not upgraded");
  }
  const auto path = "/" + lowered(data_path);
  if (path.find("/grass/") != std::string::npos ||
      lowered(string_of(source, "RootMaterialPath")).find("grass") != std::string::npos) {
    return refuse("grass", "F4FS has no PBR path for grass");
  }
  PbrSurface out;
  out.diffuse = string_of(source, "DiffuseTexture");
  out.smooth_spec = string_of(source, "SmoothSpecTexture");
  out.envmap = string_of(source, "EnvmapTexture");
  out.smoothness = get_field<float>(source, "Smoothness").value_or(1.0F);
  out.envmap_scale = get_field<float>(source, "EnvironmentMappingMaskScale").value_or(1.0F);
  out.translucent = flag_of(source, "Tree") || flag_of(source, "SubsurfaceLighting");
  out.emissive_unmasked = flag_of(source, "EmitEnabled") && string_of(source, "GlowTexture").empty();
  return out;
}

MaterialFile upgrade_bgsm_to_v22(const MaterialFile& source, std::string_view reflectance_texture,
                                 std::string_view lighting_texture, bool translucent) {
  MaterialFile out = source;
  out.trailing.clear();
  put(out, "Version", FieldValue{k_pbr_bgsm_version});
  put_flag(out, "DepthBias", false);
  put(out, "MaskWrites", FieldValue{std::uint8_t{63}});

  put_string(out, "SmoothSpecTexture", "");
  put_string(out, "SpecularTexture", reflectance_texture);
  put_string(out, "LightingTexture", lighting_texture);
  put_string(out, "FlowTexture", "");
  put_string(out, "DistanceFieldAlphaTexture", "");

  put_flag(out, "Translucency", translucent);
  put_flag(out, "TranslucencyThickObject", false);
  put_flag(out, "TranslucencyMixAlbedoWithSubsurfaceColor", true);
  put(out, "TranslucencySubsurfaceColor", FieldValue{Color3{1.0F, 1.0F, 1.0F}});
  put(out, "TranslucencyTransmissiveScale", FieldValue{1.0F});
  put(out, "TranslucencyTurbulence", FieldValue{0.5F});

  put_flag(out, "Pbr", true);
  put(out, "Smoothness", FieldValue{1.0F});
  put_flag(out, "CustomPorosity", false);
  put(out, "PorosityValue", FieldValue{0.0F});

  put(out, "LumEmittance", FieldValue{100.0F});
  put_flag(out, "UseAdaptativeEmissive", false);
  put(out, "AdaptativeEmissiveExposureOffset", FieldValue{0.0F});
  put(out, "AdaptativeEmissiveFinalExposureMin", FieldValue{0.0F});
  put(out, "AdaptativeEmissiveFinalExposureMax", FieldValue{1.0F});
  put_flag(out, "Terrain", false);

  if (flag_of(out, "EmitEnabled") && find_field(out, "EmittanceColor") == nullptr) {
    put(out, "EmittanceColor", FieldValue{Color3{1.0F, 1.0F, 1.0F}});
  }
  const auto root = lowered(string_of(out, "RootMaterialPath"));
  if (root.starts_with("template/") || root.starts_with("materials/template/")) put_string(out, "RootMaterialPath", "");

  return read_material_file(write_material_file(out));
}

}  // namespace fo4::material
