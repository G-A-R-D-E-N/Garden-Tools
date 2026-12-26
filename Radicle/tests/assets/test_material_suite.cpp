#include "fo4/core/error.hpp"
#include "fo4/io/path_text.hpp"
#include "fo4/material/material_file.hpp"
#include "fo4/material/material_json.hpp"
#include "fo4/material/material_ops.hpp"
#include "fo4/material/material_pbr.hpp"
#include "fo4/nif/shader.hpp"
#include "material_file_builder.hpp"
#include "material_asset_test_support.hpp"

#include <gtest/gtest.h>

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <limits>
#include <nlohmann/json.hpp>
#include <optional>
#include <span>
#include <stdexcept>
#include <string>
#include <string_view>
#include <variant>
#include <vector>

namespace test_material_file_suite {

namespace {

using fo4::material::Color3;
using fo4::material::MaterialFile;
using fo4::material::MaterialFormat;
using fo4::material::RawBool;

constexpr std::uint32_t kBgsmVersions[] = {0, 1, 2, 3, 6, 7, 8, 9, 10, 12, 13, 17, 20, 21, 22};
constexpr std::uint32_t kBgemVersions[] = {2, 10, 11, 15, 16, 20, 21, 22};

MaterialFile load(const std::vector<std::byte>& bytes) { return fo4::material::read_material_file(bytes); }

std::vector<std::byte> save(const MaterialFile& file) { return fo4::material::write_material_file(file); }

bool has(const MaterialFile& file, std::string_view name) {
  return fo4::material::find_field(file, name) != nullptr;
}

std::uint8_t raw_bool(const MaterialFile& file, std::string_view name) {
  const auto* field = fo4::material::find_field(file, name);
  const auto* raw = field ? std::get_if<RawBool>(&field->value) : nullptr;
  return raw ? raw->raw : 0xFF;
}

void set_u32(std::vector<std::byte>& bytes, std::size_t offset, std::uint32_t value) {
  bytes[offset] = std::byte{static_cast<std::uint8_t>(value)};
  bytes[offset + 1] = std::byte{static_cast<std::uint8_t>(value >> 8)};
  bytes[offset + 2] = std::byte{static_cast<std::uint8_t>(value >> 16)};
  bytes[offset + 3] = std::byte{static_cast<std::uint8_t>(value >> 24)};
}

std::string text_of(const MaterialFile& file, std::string_view name) {
  const auto value = fo4::material::get_field<std::string>(file, name);
  return value ? std::string(fo4::material::text(*value)) : std::string("<missing>");
}

}  // namespace

TEST(MaterialFile, BgsmRoundTripsByteIdenticalAcrossVersionsAndBranches) {
  for (const auto version : kBgsmVersions) {
    for (const bool emit : {false, true}) {
      for (const bool terrain : {false, true}) {
        const auto bytes = fo4::test::material_bgsm({.version = version, .emit = emit, .terrain = terrain});
        const auto file = load(bytes);
        ASSERT_EQ(file.format, MaterialFormat::bgsm);
        ASSERT_EQ(file.version(), version);
        EXPECT_TRUE(save(file) == bytes) << "version " << version << " emit " << emit << " terrain " << terrain;

        EXPECT_EQ(has(file, "EmittanceColor"), emit);
        EXPECT_EQ(raw_bool(file, "EmitEnabled"), emit ? 1 : 0);
        if (emit) {
          EXPECT_EQ(fo4::material::get_field<Color3>(file, "EmittanceColor"), (Color3{0.25F, 0.5F, 0.75F}));
        }
        EXPECT_EQ(has(file, "Terrain"), version >= 3);
        EXPECT_EQ(has(file, "UnkInt1"), version == 3 && terrain);
        EXPECT_EQ(has(file, "TerrainRotationAngle"), version >= 3 && terrain);
        if (version >= 3) {
          EXPECT_EQ(raw_bool(file, "Terrain"), terrain ? 1 : 0);
        }

        EXPECT_EQ(has(file, "DiffuseTexture"), true);
        EXPECT_EQ(has(file, "FlowTexture"), version > 2);
        EXPECT_EQ(has(file, "InnerLayerTexture"), version <= 2);
        EXPECT_EQ(has(file, "DisplacementTexture"), version <= 2);
        EXPECT_EQ(has(file, "DistanceFieldAlphaTexture"), version >= 17);
        EXPECT_EQ(has(file, "Translucency"), version >= 8);
        EXPECT_EQ(has(file, "RimLighting"), version < 8);
        EXPECT_EQ(has(file, "WetnessControlEnvMapScale"), version < 10);
        EXPECT_EQ(has(file, "EnvironmentMapping"), version < 10);
        EXPECT_EQ(has(file, "DepthBias"), version >= 10);
        EXPECT_EQ(has(file, "MaskWrites"), version >= 6);
        EXPECT_EQ(has(file, "Pbr"), version > 2);
        EXPECT_EQ(has(file, "CustomPorosity"), version >= 9);
        EXPECT_EQ(has(file, "LumEmittance"), version >= 12);
        EXPECT_EQ(has(file, "UseAdaptativeEmissive"), version >= 13);
        EXPECT_EQ(has(file, "BackLighting"), version < 8);
        EXPECT_EQ(has(file, "EnvironmentMappingWindow"), version < 7);
        EXPECT_EQ(has(file, "DisplacementTextureBias"), version < 3);
        EXPECT_EQ(has(file, "SkewSpecularAlpha"), version >= 1);

        EXPECT_EQ(raw_bool(file, "AlphaTest"), 2);
        EXPECT_EQ(fo4::material::get_field<std::uint32_t>(file, "TileFlags"), 0x80000003u);
        EXPECT_EQ(text_of(file, "NormalTexture"), "NoNul");
        EXPECT_EQ(text_of(file, "RootMaterialPath"), "");
        EXPECT_EQ(file.trailing.size(), 4u);
      }
    }
  }
}

TEST(MaterialFile, BgemRoundTripsByteIdenticalAcrossVersionsAndBranches) {
  for (const auto version : kBgemVersions) {
    for (const bool glass : {false, true}) {
      const auto bytes = fo4::test::material_bgem({.version = version, .glass = glass});
      const auto file = load(bytes);
      ASSERT_EQ(file.format, MaterialFormat::bgem);
      ASSERT_EQ(file.version(), version);
      EXPECT_TRUE(save(file) == bytes) << "version " << version << " glass " << glass;

      EXPECT_EQ(has(file, "SpecularTexture"), version >= 11);
      EXPECT_EQ(has(file, "GlowTexture"), version >= 11);
      EXPECT_EQ(has(file, "GlassRoughnessScratch"), version >= 21);
      EXPECT_EQ(has(file, "GlassEnabled"), version >= 21);
      EXPECT_EQ(has(file, "GlassFresnelColor"), version >= 21 && glass);
      EXPECT_EQ(has(file, "GlassBlurScaleBase"), version >= 21 && glass);
      EXPECT_EQ(has(file, "GlassBlurScaleFactor"), version >= 22 && glass);
      EXPECT_EQ(has(file, "GlassRefractionScaleBase"), version >= 21 && glass);
      if (version >= 21) {
        EXPECT_EQ(raw_bool(file, "GlassEnabled"), glass ? 1 : 0);
      }
      EXPECT_EQ(has(file, "EnvironmentMapping"), version < 10);
      EXPECT_EQ(has(file, "DepthBias"), version >= 10);
      EXPECT_EQ(has(file, "EffectEnvironmentMapping"), version >= 10);
      EXPECT_EQ(has(file, "MaskWrites"), version >= 6);
      EXPECT_EQ(has(file, "EmittanceColor"), version >= 11);
      EXPECT_EQ(has(file, "AdaptativeEmissiveExposureOffset"), version >= 15);
      EXPECT_EQ(has(file, "Glowmap"), version >= 16);
      EXPECT_EQ(has(file, "EffectPbrSpecular"), version >= 20);
      EXPECT_TRUE(has(file, "EnvmapMinLOD"));

      EXPECT_EQ(raw_bool(file, "AlphaTest"), 2);
      EXPECT_EQ(fo4::material::get_field<std::uint32_t>(file, "TileFlags"), 0x80000003u);
      EXPECT_EQ(text_of(file, "NormalTexture"), "NoNul");
      EXPECT_EQ(text_of(file, "EnvmapMaskTexture"), "");
      EXPECT_EQ(file.trailing.size(), 4u);
    }
  }
}

TEST(MaterialFile, FormatComesFromTheMagicNotFromAnExtension) {
  const auto bgem = fo4::test::material_bgem({.version = 2});
  EXPECT_EQ(load(bgem).format, MaterialFormat::bgem);
  const auto bgsm = fo4::test::material_bgsm({.version = 2});
  EXPECT_EQ(load(bgsm).format, MaterialFormat::bgsm);
}

TEST(MaterialFile, BadMagicIsAParseError) {
  auto bytes = fo4::test::material_bgsm({.version = 2});
  bytes[0] = std::byte{0};
  EXPECT_THROW(load(bytes), fo4::parse_error);
}

TEST(MaterialFile, TruncatedFilesAreParseErrors) {
  const auto bgsm = fo4::test::material_bgsm({.version = 20, .emit = true, .trailing = false});
  const auto bgem = fo4::test::material_bgem({.version = 22, .glass = true, .trailing = false});
  for (const auto* full : {&bgsm, &bgem}) {
    const std::vector<std::size_t> cuts{0, 1, 3, 4, 8, 40, full->size() - 1};
    for (const auto cut : cuts) {
      const std::vector<std::byte> truncated(full->begin(), full->begin() + static_cast<std::ptrdiff_t>(cut));
      EXPECT_THROW(load(truncated), fo4::parse_error) << "cut at " << cut;
    }
  }
}

TEST(MaterialFile, FieldLookupIsCaseInsensitive) {
  const auto file = load(fo4::test::material_bgsm({.version = 2}));
  EXPECT_TRUE(has(file, "smoothness"));
  EXPECT_EQ(fo4::material::get_field<float>(file, "SMOOTHNESS"), 0.5F);
  EXPECT_FALSE(has(file, "NoSuchField"));
}

TEST(MaterialFile, VersionAndSignatureAreReadOnly) {
  auto file = load(fo4::test::material_bgsm({.version = 2}));
  EXPECT_THROW(fo4::material::set_field(file, "Version", std::uint32_t{3}), std::invalid_argument);
  EXPECT_THROW(fo4::material::set_field(file, "signature", std::uint32_t{0}), std::invalid_argument);
  EXPECT_EQ(file.version(), 2u);
}

TEST(MaterialFile, WriterRefusesASignatureThatDisagreesWithTheFormat) {
  const auto bytes = fo4::test::material_bgsm({.version = 2});
  auto file = load(bytes);
  ASSERT_EQ(file.format, MaterialFormat::bgsm);
  file.format = MaterialFormat::bgem;
  EXPECT_THROW(save(file), std::invalid_argument);
}

TEST(MaterialFile, UnverifiedNewerVersionsAreRefused) {
  auto bgsm = fo4::test::material_bgsm({.version = 22});
  set_u32(bgsm, 4, 23);
  EXPECT_THROW(load(bgsm), fo4::parse_error);

  auto bgem = fo4::test::material_bgem({.version = 22});
  set_u32(bgem, 4, 23);
  EXPECT_THROW(load(bgem), fo4::parse_error);

  auto file = load(fo4::test::material_bgsm({.version = 22}));
  auto* version = fo4::material::find_field(file, "Version");
  ASSERT_NE(version, nullptr);
  version->value = std::uint32_t{23};
  EXPECT_THROW(save(file), std::invalid_argument);
}

TEST(MaterialFile, SetFieldRefusesAMismatchedType) {
  auto file = load(fo4::test::material_bgem({.version = 2}));
  EXPECT_FALSE(fo4::material::set_field(file, "AlphaTest", 1.0F));
  EXPECT_FALSE(fo4::material::set_field(file, "NoSuchField", true));
}

TEST(MaterialFile, SettersStoreBoolsAsZeroOrOneAndTextWithOneNul) {
  auto file = load(fo4::test::material_bgem({.version = 2}));
  ASSERT_TRUE(fo4::material::set_field(file, "AlphaTest", false));
  EXPECT_EQ(raw_bool(file, "AlphaTest"), 0);
  ASSERT_TRUE(fo4::material::set_field(file, "AlphaTest", true));
  EXPECT_EQ(raw_bool(file, "AlphaTest"), 1);

  ASSERT_TRUE(fo4::material::set_text(file, "BaseTexture", "new.dds"));
  EXPECT_EQ(text_of(file, "BaseTexture"), "new.dds");
  EXPECT_EQ(fo4::material::get_field<std::string>(file, "BaseTexture")->size(), 8u);

  ASSERT_TRUE(fo4::material::set_text(file, "BaseTexture", ""));
  EXPECT_EQ(fo4::material::get_field<std::string>(file, "BaseTexture")->size(), 1u);
}

TEST(MaterialFile, TextDropsExactlyOneTrailingNul) {
  EXPECT_EQ(fo4::material::text(std::string_view("a\0\0", 3)), std::string_view("a\0", 2));
  EXPECT_EQ(fo4::material::text(std::string_view("abc", 3)), std::string_view("abc"));
  EXPECT_EQ(fo4::material::text(std::string_view("", 0)), std::string_view(""));
}

TEST(MaterialFile, SetThenWriteChangesOnlyTheTargetField) {
  const auto bytes = fo4::test::material_bgsm({.version = 2});
  auto file = load(bytes);
  ASSERT_TRUE(fo4::material::set_field(file, "Smoothness", 0.75F));
  const auto written = save(file);
  ASSERT_EQ(written.size(), bytes.size());

  std::size_t first = bytes.size();
  std::size_t last = 0;
  for (std::size_t i = 0; i < bytes.size(); ++i) {
    if (written[i] != bytes[i]) {
      first = std::min(first, i);
      last = i;
    }
  }
  EXPECT_LT(last - first, 4u);

  const auto reread = load(written);
  ASSERT_EQ(reread.fields.size(), file.fields.size());
  for (std::size_t i = 0; i < file.fields.size(); ++i) {
    EXPECT_EQ(reread.fields[i].name, file.fields[i].name);
    if (file.fields[i].name == "Smoothness") {
      EXPECT_EQ(fo4::material::get_field<float>(reread, "Smoothness"), 0.75F);
    } else {
      EXPECT_TRUE(reread.fields[i].value == file.fields[i].value) << file.fields[i].name;
    }
  }
}

TEST(MaterialFile, SettingEmitEnabledWritesAZeroColorWhenTheColorIsAbsent) {
  const auto bytes = fo4::test::material_bgsm({.version = 20});
  auto file = load(bytes);
  ASSERT_FALSE(has(file, "EmittanceColor"));
  ASSERT_TRUE(fo4::material::set_field(file, "EmitEnabled", true));

  const auto written = save(file);
  EXPECT_EQ(written.size(), bytes.size() + 12u);
  const auto reread = load(written);
  const auto color = fo4::material::get_field<Color3>(reread, "EmittanceColor");
  ASSERT_TRUE(color.has_value());
  EXPECT_EQ(*color, (Color3{0.0F, 0.0F, 0.0F}));
  EXPECT_EQ(fo4::material::get_field<bool>(reread, "EmitEnabled"), true);
}

// Invariant: each view member reads its own named field, and a texture outside the version branch stays empty.
TEST(MaterialFile, TypedViewsReadTheNamedFieldsAndRefuseTheOtherFormat) {
  for (const auto version : {2u, 17u}) {
    const auto bgsm = load(fo4::test::material_bgsm({.version = version, .emit = true}));
    ASSERT_FALSE(fo4::material::as_bgem(bgsm).has_value());
    const auto view = fo4::material::as_bgsm(bgsm);
    ASSERT_TRUE(view.has_value());
    EXPECT_EQ(view->header.version, version);
    EXPECT_EQ(view->header.uv_offset, (std::array<float, 2>{0.5F, 0.25F}));
    EXPECT_EQ(view->header.uv_scale, (std::array<float, 2>{1.5F, 2.0F}));
    EXPECT_EQ(view->header.alpha_blend_mode, 3);
    EXPECT_EQ(view->header.blend_src, 6u);
    EXPECT_EQ(view->header.blend_dst, 7u);
    EXPECT_TRUE(view->header.alpha_test);
    EXPECT_EQ(view->header.alpha_test_ref, 128);
    EXPECT_TRUE(view->header.two_sided);
    EXPECT_EQ(view->diffuse, "Textures/d.dds");
    EXPECT_EQ(view->normal, "NoNul");
    EXPECT_EQ(view->smooth_spec, "Textures/s.dds");
    EXPECT_EQ(view->greyscale, "Textures/g.dds");
    EXPECT_EQ(view->glow, "Textures/glow.dds");
    EXPECT_EQ(view->wrinkles, "Textures/w.dds");
    EXPECT_EQ(view->envmap, version <= 2 ? "Textures/env.dds" : "");
    EXPECT_EQ(view->flow, version > 2 ? "Textures/f.dds" : "");
    EXPECT_EQ(view->distance_field_alpha, version >= 17 ? "Textures/df.dds" : "");
    EXPECT_TRUE(view->emit_enabled);
    EXPECT_EQ(view->emittance_color, (Color3{0.25F, 0.5F, 0.75F}));
  }

  const auto bgem = load(fo4::test::material_bgem({.version = 11}));
  ASSERT_FALSE(fo4::material::as_bgsm(bgem).has_value());
  const auto view = fo4::material::as_bgem(bgem);
  ASSERT_TRUE(view.has_value());
  EXPECT_EQ(view->header.alpha_test_ref, 7);
  EXPECT_EQ(view->base, "Textures/base.dds");
  EXPECT_EQ(view->grayscale, "Textures/grey.dds");
  EXPECT_EQ(view->envmap, "Textures/env.dds");
  EXPECT_EQ(view->normal, "NoNul");
  EXPECT_EQ(view->specular, "Textures/spec.dds");
  EXPECT_EQ(view->lighting, "Textures/light.dds");
  EXPECT_EQ(view->envmap_mask, "");
  EXPECT_EQ(view->glow, "Textures/glow.dds");
  EXPECT_TRUE(view->blood_enabled);
  EXPECT_FALSE(view->effect_lighting_enabled);
  EXPECT_TRUE(view->falloff_enabled);
  EXPECT_EQ(view->base_color, (Color3{1.0F, 0.9F, 0.8F}));
  EXPECT_EQ(view->base_color_scale, 0.5F);
  EXPECT_EQ(view->falloff_angles, (std::array<float, 2>{0.1F, 0.2F}));
}

namespace {

MaterialFile upgrade_source(bool emit) {
  auto file = load(fo4::test::material_bgsm({.version = 2, .emit = emit, .trailing = false}));
  fo4::material::set_text(file, "SmoothSpecTexture", "Props\\Rust_s.dds");
  fo4::material::set_field(file, "Smoothness", 0.875F);
  return file;
}

std::string field_text(const MaterialFile& file, std::string_view name) {
  const auto value = fo4::material::get_field<std::string>(file, name);
  return value ? std::string(fo4::material::text(*value)) : std::string("<absent>");
}

std::string refusal(const MaterialFile& source, std::string_view data_path = "materials/props/rust.bgsm") {
  const auto surface = fo4::material::pbr_surface(source, data_path);
  return surface ? std::string("ok") : surface.error().code;
}

}  // namespace

// Detects: an upgrade that reads the wrong texture or scalar from the version 2 source.
TEST(MaterialPbrUpgrade, SurfaceReadsTheTexturesAndScalarsTheConversionNeeds) {
  const auto surface = fo4::material::pbr_surface(upgrade_source(false), "materials/props/rust.bgsm");

  ASSERT_TRUE(surface.has_value()) << surface.error().message;
  EXPECT_EQ(surface->diffuse, "Textures/d.dds");
  EXPECT_EQ(surface->smooth_spec, "Props\\Rust_s.dds");
  EXPECT_EQ(surface->envmap, "Textures/env.dds");
  EXPECT_EQ(surface->smoothness, 0.875F);
  EXPECT_EQ(surface->envmap_scale, 0.125F);
  EXPECT_FALSE(surface->translucent);
  EXPECT_FALSE(surface->emissive_unmasked);
}

// Detects: an upgrade that accepts a material F4FS has no correct output for.
TEST(MaterialPbrUpgrade, RefusesOtherVersionsFormatsSkinAndGrass) {
  EXPECT_EQ(refusal(upgrade_source(false)), "ok");
  EXPECT_EQ(refusal(load(fo4::test::material_bgsm({.version = 22, .trailing = false}))), "already_pbr");
  EXPECT_EQ(refusal(load(fo4::test::material_bgsm({.version = 17, .trailing = false}))), "unsupported_version");
  EXPECT_EQ(refusal(load(fo4::test::material_bgem({.version = 2}))), "not_bgsm");

  auto hair = upgrade_source(false);
  ASSERT_TRUE(fo4::material::set_field(hair, "Hair", true));
  EXPECT_EQ(refusal(hair), "skin");

  EXPECT_EQ(refusal(upgrade_source(false), "materials/landscape/grass/a.bgsm"), "grass");
  auto rooted = upgrade_source(false);
  ASSERT_TRUE(fo4::material::set_text(rooted, "RootMaterialPath", "template\\GrassTemplate.bgsm"));
  EXPECT_EQ(refusal(rooted), "grass");
}

// Detects: a version 22 file that loses the source's own values or does not carry the F4FS settings and textures.
TEST(MaterialPbrUpgrade, WritesVersion22WithTheF4fsSettingsAndKeepsSourceValues) {
  const auto upgraded = fo4::material::upgrade_bgsm_to_v22(upgrade_source(true), "Props\\Rust_r.dds",
                                                           "Props\\Rust_l.dds", true);

  const auto file = load(save(upgraded));
  EXPECT_EQ(file.version(), 22u);
  EXPECT_EQ(field_text(file, "DiffuseTexture"), "Textures/d.dds");
  EXPECT_EQ(field_text(file, "SmoothSpecTexture"), "");
  EXPECT_EQ(field_text(file, "SpecularTexture"), "Props\\Rust_r.dds");
  EXPECT_EQ(field_text(file, "LightingTexture"), "Props\\Rust_l.dds");
  EXPECT_EQ(field_text(file, "FlowTexture"), "");
  EXPECT_EQ(fo4::material::get_field<bool>(file, "Pbr"), true);
  EXPECT_EQ(fo4::material::get_field<bool>(file, "Translucency"), true);
  EXPECT_EQ(fo4::material::get_field<float>(file, "Smoothness"), 1.0F);
  EXPECT_EQ(fo4::material::get_field<bool>(file, "EmitEnabled"), true);
  EXPECT_EQ(fo4::material::get_field<Color3>(file, "EmittanceColor"), (Color3{0.25F, 0.5F, 0.75F}));
  EXPECT_EQ(fo4::material::get_field<float>(file, "LumEmittance"), 100.0F);
  EXPECT_EQ(fo4::material::get_field<std::uint8_t>(file, "MaskWrites"), std::uint8_t{63});
}

// Detects: a smoothness curve, metal mask or reflectance encoding that drifts from the F4FS format.
TEST(MaterialPbrUpgrade, PixelMathFollowsTheF4fsCurves) {
  EXPECT_NEAR(fo4::material::pbr_smoothness(0.0F, 1.0F), 0.059F, 1e-5F);
  EXPECT_NEAR(fo4::material::pbr_smoothness(1.0F, 1.0F), 0.792F, 1e-5F);
  EXPECT_NEAR(fo4::material::pbr_smoothness(1.0F, 0.5F), 0.512F, 1e-5F);

  const std::vector<std::uint8_t> spec{255, 255, 0, 255, 255, 0, 0, 255};
  EXPECT_EQ(fo4::material::pbr_lighting_pixels(spec, 1.0F, false),
            (std::vector<std::uint8_t>{202, 255, 0, 255, 15, 255, 0, 255}));
  EXPECT_FALSE(fo4::material::pbr_gloss_is_flat(spec));
  EXPECT_TRUE(fo4::material::pbr_gloss_is_flat(std::vector<std::uint8_t>{0, 90, 0, 255, 0, 90, 0, 255}));

  const auto metal = fo4::material::pbr_metal_mask(spec, 1.0F);
  EXPECT_EQ(metal, (std::vector<float>{1.0F, 0.0F}));
  EXPECT_EQ(fo4::material::pbr_grey_reflectance(metal),
            (std::vector<std::uint8_t>{64, 64, 64, 255, 10, 10, 10, 255}));
  const std::vector<float> dielectric{0.0F};
  const std::vector<std::uint8_t> diffuse{200, 40, 10, 255};
  EXPECT_EQ(fo4::material::pbr_tinted_reflectance(dielectric, {1.0F, 1.0F, 1.0F}, diffuse),
            (std::vector<std::uint8_t>{56, 56, 56, 255}));
}

// Detects: a metal test that takes the default cube for metal, or a tint taken from a grey cube.
TEST(MaterialPbrUpgrade, OnlyMetalCubeNamesAndColouredCubesTintTheReflectance) {
  EXPECT_TRUE(fo4::material::pbr_is_metal_cube("Shared\\Cubemaps\\MetalChrome01Cube_e.dds"));
  EXPECT_FALSE(fo4::material::pbr_is_metal_cube("Shared\\Cubemaps\\MetalDefaultOutside1.dds"));
  EXPECT_FALSE(fo4::material::pbr_is_metal_cube("Shared\\Cubemaps\\OutsideCube.dds"));
  EXPECT_FALSE(fo4::material::pbr_is_metal_cube(""));

  EXPECT_FALSE(fo4::material::pbr_cube_tint(std::vector<std::uint8_t>{128, 128, 128, 255}).has_value());
  const auto tint = fo4::material::pbr_cube_tint(std::vector<std::uint8_t>{255, 128, 0, 255});
  ASSERT_TRUE(tint.has_value());
  EXPECT_NEAR(0.2126F * (*tint)[0] + 0.7152F * (*tint)[1] + 0.0722F * (*tint)[2], 1.0F, 1e-4F);
  EXPECT_GT((*tint)[0], (*tint)[1]);

  const std::vector<std::uint8_t> two{0, 0, 0, 255, 100, 100, 100, 255};
  EXPECT_EQ(fo4::material::pbr_resample(two, 2, 1, 1, 1), (std::vector<std::uint8_t>{50, 50, 50, 255}));
}

}  // namespace test_material_file_suite

namespace test_material_json_suite {

namespace {

using fo4::material::Color3;
using fo4::material::MaterialFile;
using fo4::material::RawBool;

constexpr std::uint32_t kBgsmVersions[] = {0, 1, 2, 3, 6, 7, 8, 9, 10, 12, 13, 17, 20, 21, 22};
constexpr std::uint32_t kBgemVersions[] = {2, 10, 11, 15, 16, 20, 21, 22};

MaterialFile load(const std::vector<std::byte>& bytes) { return fo4::material::read_material_file(bytes); }

std::vector<std::byte> via_json(const std::vector<std::byte>& bytes) {
  return fo4::material::write_material_file(fo4::material::material_from_json(fo4::material::to_json(load(bytes))));
}

float float_of_bits(std::uint32_t bits) {
  float value{};
  std::memcpy(&value, &bits, sizeof(value));
  return value;
}

}  // namespace

// Detects: the JSON conversion must not drop, retype or reorder a field for any version or branch.
TEST(MaterialJson, BgsmRoundTripsByteIdenticalAcrossVersionsAndBranches) {
  for (const auto version : kBgsmVersions) {
    for (const bool emit : {false, true}) {
      for (const bool terrain : {false, true}) {
        const auto bytes = fo4::test::material_bgsm({.version = version, .emit = emit, .terrain = terrain});
        EXPECT_TRUE(via_json(bytes) == bytes) << "version " << version << " emit " << emit << " terrain " << terrain;
      }
    }
  }
}

// Detects: BGEM must round-trip too, including the glass branch that only exists from version 21.
TEST(MaterialJson, BgemRoundTripsByteIdenticalAcrossVersionsAndBranches) {
  for (const auto version : kBgemVersions) {
    for (const bool glass : {false, true}) {
      const auto bytes = fo4::test::material_bgem({.version = version, .glass = glass});
      EXPECT_TRUE(via_json(bytes) == bytes) << "version " << version << " glass " << glass;
    }
  }
}

// Detects: trailing opaque bytes, a string without its NUL and a raw bool of 2 must survive the JSON mapping.
TEST(MaterialJson, KeepsTrailingBytesMissingNulAndRawBoolBytes) {
  const auto bytes = fo4::test::material_bgsm({.version = 20});
  const auto json = fo4::material::to_json(load(bytes));
  EXPECT_NE(json.find("\"trailing\": \"deadbeef\""), std::string::npos);
  EXPECT_NE(json.find("\"noNul\": true"), std::string::npos);
  const auto back = fo4::material::material_from_json(json);
  EXPECT_EQ(back.trailing.size(), 4u);
  const auto* alpha_test = fo4::material::find_field(back, "AlphaTest");
  ASSERT_NE(alpha_test, nullptr);
  EXPECT_EQ(std::get<RawBool>(alpha_test->value).raw, 2);
}

// Detects: NaN, infinity, negative zero and denormals must keep their exact bits.
TEST(MaterialJson, FloatsKeepTheirExactBits) {
  const std::uint32_t patterns[] = {0x7FC00001u, 0x7F800000u, 0xFF800000u, 0x80000000u, 0x00000001u, 0x3DCCCCCDu, 0x7F7FFFFFu};
  for (const auto bits : patterns) {
    auto file = load(fo4::test::material_bgsm({.version = 20, .emit = true}));
    ASSERT_TRUE(fo4::material::set_field(file, "Alpha", float_of_bits(bits)));
    ASSERT_TRUE(fo4::material::set_field(file, "EmittanceColor", Color3{float_of_bits(bits), 1.0F, float_of_bits(bits)}));
    const auto bytes = fo4::material::write_material_file(file);
    EXPECT_TRUE(via_json(bytes) == bytes) << std::hex << bits;
  }
}

// Detects: a plain 0.1 float must read as 0.1 in the JSON, not as 0.10000000149011612.
TEST(MaterialJson, FiniteFloatsPrintTheirShortestForm) {
  auto file = load(fo4::test::material_bgsm({.version = 20}));
  ASSERT_TRUE(fo4::material::set_field(file, "Alpha", 0.1F));
  const auto json = fo4::material::to_json(file);
  EXPECT_NE(json.find("0.1\n"), std::string::npos);
  EXPECT_EQ(json.find("0.1000000"), std::string::npos);
}

// Detects: a code-page texture path is not valid UTF-8 and must not make the JSON writer throw or change the bytes.
TEST(MaterialJson, NonUtf8StringsRoundTripThroughHex) {
  auto file = load(fo4::test::material_bgsm({.version = 20}));
  std::string odd = "Textures/caf\xE9.dds";
  odd.push_back('\0');
  ASSERT_TRUE(fo4::material::set_field(file, "DiffuseTexture", odd));
  const auto bytes = fo4::material::write_material_file(file);
  const auto json = fo4::material::to_json(load(bytes));
  EXPECT_NE(json.find("\"hex\""), std::string::npos);
  EXPECT_TRUE(via_json(bytes) == bytes);
}

// Detects: an edited path in the JSON must reach the written file with its NUL terminator.
TEST(MaterialJson, EditedTextureIsWrittenBackWithItsNul) {
  const auto bytes = fo4::test::material_bgsm({.version = 20});
  auto json = fo4::material::to_json(load(bytes));
  const std::string old_path = "Textures/d.dds";
  const auto at = json.find(old_path);
  ASSERT_NE(at, std::string::npos);
  json.replace(at, old_path.size(), "Textures/new.dds");
  const auto file = fo4::material::material_from_json(json);
  const auto value = fo4::material::get_field<std::string>(file, "DiffuseTexture");
  ASSERT_TRUE(value.has_value());
  EXPECT_EQ(*value, std::string("Textures/new.dds") + '\0');
}

// Detects: a typo in a field name must be reported and not silently turned into a default value.
TEST(MaterialJson, RejectsUnknownFieldsBadTypesAndBadDocuments) {
  const auto bytes = fo4::test::material_bgsm({.version = 20});
  const auto good = fo4::material::to_json(load(bytes));

  auto typo = good;
  typo.replace(typo.find("\"AlphaTestRef\""), 14, "\"AlphaTestRff\"");
  EXPECT_THROW(fo4::material::material_from_json(typo), std::invalid_argument);

  auto retyped = good;
  retyped.replace(retyped.find("\"u8\""), 4, "\"u32\"");
  EXPECT_THROW(fo4::material::material_from_json(retyped), std::invalid_argument);

  EXPECT_THROW(fo4::material::material_from_json("[]"), std::invalid_argument);
  EXPECT_THROW(fo4::material::material_from_json("not json"), std::invalid_argument);
  EXPECT_THROW(fo4::material::material_from_json(R"({"format":"bgsm","version":99,"fields":[]})"), std::invalid_argument);
  EXPECT_THROW(fo4::material::material_from_json(R"({"format":"xyz","version":2,"fields":[]})"), std::invalid_argument);
  EXPECT_THROW(fo4::material::material_from_json(R"({"format":"bgsm","version":2,"fields":[{"name":"Version","type":"u32","value":3}]})"),
               std::invalid_argument);
}

// Detects: a field that the layout reads only when another flag is set must be rejected when that flag is off.
TEST(MaterialJson, RejectsAConditionalFieldWhileItsSwitchIsOff) {
  const auto bytes = fo4::test::material_bgsm({.version = 20, .emit = true});
  auto json = fo4::material::to_json(load(bytes));
  const auto at = json.find("\"name\": \"EmitEnabled\"");
  ASSERT_NE(at, std::string::npos);
  const auto value = json.find("true", at);
  ASSERT_NE(value, std::string::npos);
  json.replace(value, 4, "false");
  EXPECT_THROW(fo4::material::material_from_json(json), std::invalid_argument);
}

// Detects: a field left out of the JSON must be reported and not silently written as zero.
TEST(MaterialJson, RejectsAMissingField) {
  const auto bytes = fo4::test::material_bgsm({.version = 20});
  auto doc = nlohmann::json::parse(fo4::material::to_json(load(bytes)));
  auto& fields = doc["fields"];
  const auto before = fields.size();
  for (auto it = fields.begin(); it != fields.end(); ++it) {
    if ((*it)["name"] == "AlphaTestRef") {
      fields.erase(it);
      break;
    }
  }
  ASSERT_EQ(fields.size(), before - 1);
  EXPECT_THROW(fo4::material::material_from_json(doc.dump()), std::invalid_argument);
}

}  // namespace test_material_json_suite

namespace test_material_resolved_suite {

using fo4::env::MaterialSubstitution;
using fo4::material::AlphaMode;
using fo4::material::apply_material_swap;
using fo4::material::Color3;
using fo4::material::resolve_material;
using fo4::material::ResolvedMaterial;
using fo4::nif::AlphaBlendMode;
using namespace resolved_fixture;

namespace {

constexpr const char* k_box = "Materials\\Props\\Box.bgsm";
constexpr const char* k_box_file = "materials/props/box.bgsm";

bool has_warning(const ResolvedMaterial& rm, std::string_view needle) {
  return std::ranges::any_of(rm.warnings, [&](const std::string& w) { return w.find(needle) != std::string::npos; });
}

Scene boxed() {
  Scene scene;
  scene.material = k_box;
  scene.slots = {"textures\\a_d.dds"};
  return scene;
}

}  // namespace

// Detects: a shape with no material file that must report the NIF shader, texture set and alpha property as they stand, not an empty material.
TEST(MaterialResolved, NifOnlyShapeMustCarryTheShaderTexturesAndAlphaProperty) {
  fo4::test::TempDataDir dir;
  const auto assets = open_dir(dir);
  Scene scene;
  scene.slots = {"textures\\a_d.dds", "a_n.dds"};
  scene.alpha = true;
  const auto loaded = lighting(scene);

  const auto rm = resolve_material(loaded.file, loaded.shape, assets);

  EXPECT_EQ(rm.source, ResolvedMaterial::Source::nif_only);
  EXPECT_TRUE(rm.material_path.empty());
  EXPECT_EQ(rm.textures[0], "textures/a_d.dds");
  EXPECT_EQ(rm.textures[1], "textures/a_n.dds");
  EXPECT_TRUE(rm.textures[2].empty());
  EXPECT_EQ(rm.alpha_mode, AlphaMode::blend);
  EXPECT_EQ(rm.blend_src, AlphaBlendMode::SourceAlpha);
  EXPECT_EQ(rm.blend_dst, AlphaBlendMode::InverseSourceAlpha);
  EXPECT_FLOAT_EQ(rm.alpha, 0.5F);
  EXPECT_FLOAT_EQ(rm.uv_offset[0], 0.25F);
  EXPECT_FLOAT_EQ(rm.uv_offset[1], 0.5F);
  EXPECT_FLOAT_EQ(rm.uv_scale[0], 2.0F);
  EXPECT_FLOAT_EQ(rm.uv_scale[1], 3.0F);
  EXPECT_FALSE(rm.swapped);
  EXPECT_FALSE(rm.color_remapping_index.has_value());
  EXPECT_TRUE(rm.warnings.empty());
}

// Detects: a NIF alpha property with the test bit that must give an alpha-tested material with the NIF threshold, not an opaque one.
TEST(MaterialResolved, NifAlphaTestPropertyMustGiveTestModeWithItsThreshold) {
  fo4::test::TempDataDir dir;
  const auto assets = open_dir(dir);
  Scene scene;
  scene.alpha = true;
  scene.alpha_flags = 0x1200;
  scene.threshold = 77;
  const auto loaded = lighting(scene);

  const auto rm = resolve_material(loaded.file, loaded.shape, assets);

  EXPECT_EQ(rm.alpha_mode, AlphaMode::test);
  EXPECT_EQ(rm.alpha_threshold, 77);
}

// Detects: a shape that names its own BGSM that must take textures, UVs, blend factors and emissive from the file, not the NIF.
TEST(MaterialResolved, OwnBgsmMustSupplyTexturesUvAlphaAndEmissive) {
  fo4::test::TempDataDir dir;
  put(dir, k_box_file, bgsm(true));
  const auto assets = open_dir(dir);
  const auto loaded = lighting(boxed());

  const auto rm = resolve_material(loaded.file, loaded.shape, assets);

  EXPECT_EQ(rm.source, ResolvedMaterial::Source::bgsm);
  EXPECT_EQ(rm.nif_material_path, k_box_file);
  EXPECT_EQ(rm.material_path, k_box_file);
  EXPECT_EQ(rm.textures[0], "textures/d.dds");
  EXPECT_EQ(rm.textures[1], "textures/nonul");
  EXPECT_EQ(rm.textures[2], "textures/glow.dds");
  EXPECT_EQ(rm.textures[3], "textures/g.dds");
  EXPECT_EQ(rm.textures[4], "textures/env.dds");
  EXPECT_EQ(rm.textures[7], "textures/s.dds");
  EXPECT_FLOAT_EQ(rm.uv_offset[0], 0.5F);
  EXPECT_FLOAT_EQ(rm.uv_offset[1], 0.25F);
  EXPECT_FLOAT_EQ(rm.uv_scale[0], 1.5F);
  EXPECT_FLOAT_EQ(rm.uv_scale[1], 2.0F);
  EXPECT_EQ(rm.alpha_mode, AlphaMode::blend);
  EXPECT_EQ(rm.blend_src, AlphaBlendMode::SourceAlpha);
  EXPECT_EQ(rm.blend_dst, AlphaBlendMode::InverseSourceAlpha);
  EXPECT_TRUE(rm.two_sided);
  EXPECT_FLOAT_EQ(rm.emissive.r, 0.25F);
  EXPECT_FLOAT_EQ(rm.emissive.g, 0.5F);
  EXPECT_FLOAT_EQ(rm.emissive.b, 0.75F);
  EXPECT_FLOAT_EQ(rm.emissive_mult, 0.9F);
}

// Detects: a BGSM texture that is missing from disk while the NIF texture exists, which must keep the NIF texture and not point at a file that is not there.
TEST(MaterialResolved, TextureMissingOnDiskMustKeepTheNifTexture) {
  fo4::test::TempDataDir dir;
  put(dir, k_box_file, bgsm());
  touch(dir, "textures/a_d.dds");
  const auto assets = open_dir(dir);
  const auto loaded = lighting(boxed());

  const auto rm = resolve_material(loaded.file, loaded.shape, assets);

  EXPECT_EQ(rm.textures[0], "textures/a_d.dds");
  EXPECT_EQ(rm.textures[1], "textures/nonul");
}

// Detects: a BGSM texture that exists next to a NIF texture that also exists, which must win because the material file is authoritative.
TEST(MaterialResolved, ExistingBgsmTextureMustBeatTheNifTexture) {
  fo4::test::TempDataDir dir;
  put(dir, k_box_file, bgsm());
  touch(dir, "textures/a_d.dds");
  touch(dir, "textures/d.dds");
  const auto assets = open_dir(dir);
  const auto loaded = lighting(boxed());

  EXPECT_EQ(resolve_material(loaded.file, loaded.shape, assets).textures[0], "textures/d.dds");
}

// Detects: a BGSM with the test flag and no blend that must beat the NIF blend property and give alpha test with the BGSM reference, not blend.
TEST(MaterialResolved, BgsmAlphaTestMustWinOverTheNifBlendProperty) {
  fo4::test::TempDataDir dir;
  auto file = bgsm();
  ASSERT_TRUE(fo4::material::set_field<std::uint8_t>(file, "AlphaBlendMode0", 0));
  ASSERT_TRUE(fo4::material::set_field<std::uint8_t>(file, "AlphaTestRef", 200));
  put(dir, k_box_file, file);
  const auto assets = open_dir(dir);
  auto scene = boxed();
  scene.alpha = true;
  const auto loaded = lighting(scene);

  const auto rm = resolve_material(loaded.file, loaded.shape, assets);

  EXPECT_EQ(rm.alpha_mode, AlphaMode::test);
  EXPECT_EQ(rm.alpha_threshold, 200);
}

// Detects: a BGSM with neither blend nor test that must make the material opaque, not keep the NIF blend it overrides.
TEST(MaterialResolved, BgsmWithoutBlendOrTestMustBeOpaque) {
  fo4::test::TempDataDir dir;
  auto file = bgsm();
  ASSERT_TRUE(fo4::material::set_field<std::uint8_t>(file, "AlphaBlendMode0", 0));
  ASSERT_TRUE(fo4::material::set_field<bool>(file, "AlphaTest", false));
  put(dir, k_box_file, file);
  const auto assets = open_dir(dir);
  auto scene = boxed();
  scene.alpha = true;
  const auto loaded = lighting(scene);

  EXPECT_EQ(resolve_material(loaded.file, loaded.shape, assets).alpha_mode, AlphaMode::opaque);
}

// Detects: a BGEM on an effect shader that must fill only the empty slots and report the BGEM base colour as emissive, not overwrite the NIF base texture.
TEST(MaterialResolved, BgemOnAnEffectShaderMustFillEmptySlotsAndSupplyTheBaseColour) {
  fo4::test::TempDataDir dir;
  const auto file = bgem();
  put(dir, "materials/fx/glow.bgem", file);
  const auto assets = open_dir(dir);
  const auto loaded = effect("Materials\\Fx\\Glow.bgem", {"textures\\n_base.dds"});

  const auto rm = resolve_material(loaded.file, loaded.shape, assets);

  EXPECT_EQ(rm.source, ResolvedMaterial::Source::bgem);
  EXPECT_EQ(rm.material_path, "materials/fx/glow.bgem");
  EXPECT_EQ(rm.textures[0], "textures/n_base.dds");
  EXPECT_EQ(rm.textures[1], "textures/nonul");
  EXPECT_EQ(rm.textures[3], "textures/grey.dds");
  EXPECT_EQ(rm.textures[4], "textures/env.dds");
  EXPECT_TRUE(rm.textures[2].empty());
  EXPECT_TRUE(rm.textures[7].empty());
  const auto base = fo4::material::get_field<Color3>(file, "BaseColor");
  ASSERT_TRUE(base.has_value());
  EXPECT_EQ(rm.emissive, *base);
  EXPECT_EQ(rm.alpha_mode, AlphaMode::blend);
}

// Detects: a missing material file that must leave the NIF values in place and say so in warnings, not throw or return an empty material.
TEST(MaterialResolved, MissingMaterialMustKeepTheNifValuesWithAWarning) {
  fo4::test::TempDataDir dir;
  const auto assets = open_dir(dir);
  const auto loaded = lighting(boxed());

  const auto rm = resolve_material(loaded.file, loaded.shape, assets);

  EXPECT_EQ(rm.source, ResolvedMaterial::Source::nif_only);
  EXPECT_TRUE(rm.material_path.empty());
  EXPECT_EQ(rm.textures[0], "textures/a_d.dds");
  EXPECT_TRUE(has_warning(rm, "material not found")) << (rm.warnings.empty() ? "" : rm.warnings.front());
}

// Detects: a corrupt material file that must keep the NIF values with a warning, not abort the whole resolve.
TEST(MaterialResolved, CorruptMaterialMustKeepTheNifValuesWithAWarning) {
  fo4::test::TempDataDir dir;
  dir.write(k_box_file, {std::byte{1}, std::byte{2}, std::byte{3}}, 0);
  const auto assets = open_dir(dir);
  const auto loaded = lighting(boxed());

  const auto rm = resolve_material(loaded.file, loaded.shape, assets);

  EXPECT_EQ(rm.source, ResolvedMaterial::Source::nif_only);
  EXPECT_EQ(rm.textures[0], "textures/a_d.dds");
  EXPECT_TRUE(has_warning(rm, "material not read"));
}

// Detects: a root material on a NIF without an own material that must only fill empty slots and give the blend the NIF lacks, not replace the NIF texture.
TEST(MaterialResolved, RootMaterialTemplateMustOnlyFillEmptySlots) {
  fo4::test::TempDataDir dir;
  put(dir, "materials/props/tpl.bgsm", bgsm());
  const auto assets = open_dir(dir);
  Scene scene;
  scene.slots = {"textures\\a_d.dds"};
  scene.root = "Materials\\Props\\Tpl.bgsm";
  const auto loaded = lighting(scene);

  const auto rm = resolve_material(loaded.file, loaded.shape, assets);

  EXPECT_EQ(rm.source, ResolvedMaterial::Source::bgsm);
  EXPECT_EQ(rm.material_path, "materials/props/tpl.bgsm");
  EXPECT_EQ(rm.textures[0], "textures/a_d.dds");
  EXPECT_EQ(rm.textures[1], "textures/nonul");
  EXPECT_EQ(rm.textures[3], "textures/g.dds");
  EXPECT_EQ(rm.alpha_mode, AlphaMode::blend);
}

// Detects: a root material ending _wet.bgsm that must set has_wet and not be loaded, as the wet variant is a runtime overlay.
TEST(MaterialResolved, WetRootMaterialMustSetHasWetWithoutLoadingIt) {
  fo4::test::TempDataDir dir;
  put(dir, "materials/props/x_wet.bgsm", bgsm());
  const auto assets = open_dir(dir);
  Scene scene;
  scene.slots = {"textures\\a_d.dds"};
  scene.root = "Materials\\Props\\X_wet.bgsm";
  const auto loaded = lighting(scene);

  const auto rm = resolve_material(loaded.file, loaded.shape, assets);

  EXPECT_TRUE(rm.has_wet);
  EXPECT_TRUE(rm.material_path.empty());
  EXPECT_TRUE(rm.textures[1].empty());
  EXPECT_TRUE(rm.warnings.empty());
}

// Detects: glow that must need emit, the glowmap flag and a glow texture together, not any one of them.
TEST(MaterialResolved, GlowMustNeedEmitGlowmapAndAGlowTexture) {
  const auto glow_of = [](bool emit, bool glowmap) {
    fo4::test::TempDataDir dir;
    auto file = bgsm(emit);
    EXPECT_TRUE(fo4::material::set_field<bool>(file, "Glowmap", glowmap));
    put(dir, k_box_file, file);
    const auto assets = open_dir(dir);
    const auto loaded = lighting(boxed());
    return resolve_material(loaded.file, loaded.shape, assets).has_glow;
  };

  EXPECT_TRUE(glow_of(true, true));
  EXPECT_FALSE(glow_of(true, false));
  EXPECT_FALSE(glow_of(false, true));
}

// Detects: a matching swap that must re-resolve from the replacement BGSM and carry the remapping index, not just rename the path.
TEST(MaterialResolved, SwapMustReResolveFromTheReplacementMaterial) {
  fo4::test::TempDataDir dir;
  auto box = bgsm(true);
  ASSERT_TRUE(fo4::material::set_field<bool>(box, "Glowmap", true));
  put(dir, k_box_file, box);
  auto rust = bgsm();
  ASSERT_TRUE(fo4::material::set_text(rust, "DiffuseTexture", "Textures/rust_d.dds"));
  put(dir, "materials/props/rust.bgsm", rust);
  const auto assets = open_dir(dir);
  const auto loaded = lighting(boxed());
  auto rm = resolve_material(loaded.file, loaded.shape, assets);
  ASSERT_TRUE(rm.has_glow);

  const MaterialSubstitution swap{"Materials\\Props\\Box.bgsm", "Materials\\Props\\Rust.bgsm", 0.5F};
  ASSERT_TRUE(apply_material_swap(rm, loaded.file, loaded.shape, assets, swap));

  EXPECT_TRUE(rm.swapped);
  EXPECT_EQ(rm.material_path, "materials/props/rust.bgsm");
  EXPECT_EQ(rm.nif_material_path, k_box_file);
  EXPECT_EQ(rm.textures[0], "textures/rust_d.dds");
  EXPECT_FALSE(rm.has_glow);
  ASSERT_TRUE(rm.color_remapping_index.has_value());
  EXPECT_FLOAT_EQ(*rm.color_remapping_index, 0.5F);
}

TEST(MaterialResolved, MissingReplacementKeepsOriginalAndReportsFailure) {
  fo4::test::TempDataDir dir;
  put(dir, k_box_file, bgsm());
  const auto assets = open_dir(dir);
  const auto loaded = lighting(boxed());
  auto rm = resolve_material(loaded.file, loaded.shape, assets);
  const auto original_texture = rm.textures[0];
  const MaterialSubstitution swap{"Materials/Props/Box.bgsm", "Materials/Props/Missing.bgsm", 0.5F};
  EXPECT_FALSE(apply_material_swap(rm, loaded.file, loaded.shape, assets, swap));
  EXPECT_EQ(rm.material_path, k_box_file);
  EXPECT_EQ(rm.textures[0], original_texture);
  EXPECT_FALSE(rm.swapped);
  EXPECT_FALSE(rm.color_remapping_index.has_value());
  EXPECT_TRUE(has_warning(rm, "material not found"));
}

// Detects: a substitution whose original is a different material that must return false and leave the material untouched.
TEST(MaterialResolved, SwapForAnotherOriginalMustChangeNothing) {
  fo4::test::TempDataDir dir;
  put(dir, k_box_file, bgsm());
  put(dir, "materials/props/rust.bgsm", bgsm());
  const auto assets = open_dir(dir);
  const auto loaded = lighting(boxed());
  auto rm = resolve_material(loaded.file, loaded.shape, assets);

  const MaterialSubstitution swap{"Materials\\Props\\Other.bgsm", "Materials\\Props\\Rust.bgsm", 0.5F};
  EXPECT_FALSE(apply_material_swap(rm, loaded.file, loaded.shape, assets, swap));

  EXPECT_FALSE(rm.swapped);
  EXPECT_EQ(rm.material_path, k_box_file);
  EXPECT_FALSE(rm.color_remapping_index.has_value());
}

// Detects: a substitution that only carries a remapping index that must keep the material and set the index.
TEST(MaterialResolved, IndexOnlySwapMustKeepTheMaterial) {
  fo4::test::TempDataDir dir;
  put(dir, k_box_file, bgsm());
  const auto assets = open_dir(dir);
  const auto loaded = lighting(boxed());
  auto rm = resolve_material(loaded.file, loaded.shape, assets);

  const MaterialSubstitution swap{"Materials\\Props\\Box.bgsm", std::nullopt, 0.25F};
  ASSERT_TRUE(apply_material_swap(rm, loaded.file, loaded.shape, assets, swap));

  EXPECT_TRUE(rm.swapped);
  EXPECT_EQ(rm.material_path, k_box_file);
  EXPECT_EQ(rm.textures[0], "textures/d.dds");
  ASSERT_TRUE(rm.color_remapping_index.has_value());
  EXPECT_FLOAT_EQ(*rm.color_remapping_index, 0.25F);
}

// Detects: a swap original written without the Materials prefix that must still match, as the records store both forms.
TEST(MaterialResolved, SwapOriginalWithoutTheMaterialsPrefixMustMatch) {
  fo4::test::TempDataDir dir;
  put(dir, k_box_file, bgsm());
  put(dir, "materials/props/rust.bgsm", bgsm());
  const auto assets = open_dir(dir);
  const auto loaded = lighting(boxed());
  auto rm = resolve_material(loaded.file, loaded.shape, assets);

  const MaterialSubstitution swap{"Props\\Box.bgsm", "Props\\Rust.bgsm", std::nullopt};

  EXPECT_TRUE(apply_material_swap(rm, loaded.file, loaded.shape, assets, swap));
  EXPECT_EQ(rm.material_path, "materials/props/rust.bgsm");
}

// Detects: a substitution list where only a later entry matches that must still apply, not stop at the first miss.
TEST(MaterialResolved, SwapListMustApplyTheFirstMatchingEntry) {
  fo4::test::TempDataDir dir;
  put(dir, k_box_file, bgsm());
  put(dir, "materials/props/rust.bgsm", bgsm());
  const auto assets = open_dir(dir);
  const auto loaded = lighting(boxed());
  auto rm = resolve_material(loaded.file, loaded.shape, assets);

  const std::vector<MaterialSubstitution> swaps{{"Materials\\Props\\Other.bgsm", std::nullopt, 0.1F},
                                                {"Materials\\Props\\Box.bgsm", "Materials\\Props\\Rust.bgsm", 0.75F}};

  EXPECT_TRUE(apply_material_swap(rm, loaded.file, loaded.shape, assets, std::span<const MaterialSubstitution>(swaps)));
  EXPECT_EQ(rm.material_path, "materials/props/rust.bgsm");
  ASSERT_TRUE(rm.color_remapping_index.has_value());
  EXPECT_FLOAT_EQ(*rm.color_remapping_index, 0.75F);
}

// Detects: a wildcard entry that does not apply, loses the matched text, or applies a colour index the game reads by exact name only.
TEST(MaterialResolved, SwapMustCarryWildcardTextIntoTheReplacement) {
  fo4::test::TempDataDir dir;
  put(dir, k_box_file, bgsm());
  put(dir, "materials/props/rust/box_old.bgsm", bgsm());
  const auto assets = open_dir(dir);
  const auto loaded = lighting(boxed());
  auto rm = resolve_material(loaded.file, loaded.shape, assets);

  const MaterialSubstitution swap{"Props\\*.bgsm", "Props\\Rust\\*_old.bgsm", 0.123F};

  EXPECT_TRUE(apply_material_swap(rm, loaded.file, loaded.shape, assets, swap));
  EXPECT_EQ(rm.material_path, "materials/props/rust/box_old.bgsm");
  EXPECT_NE(rm.color_remapping_index, std::optional<float>(0.123F));

  auto masked = resolve_material(loaded.file, loaded.shape, assets);
  const MaterialSubstitution any_one{"Props\\*o?.bgsm", "Props\\Rust\\*ox_old.bgsm", std::nullopt};

  EXPECT_TRUE(apply_material_swap(masked, loaded.file, loaded.shape, assets, any_one));
  EXPECT_EQ(masked.material_path, "materials/props/rust/box_old.bgsm");
}

// Detects: an earlier wildcard entry winning over a later exact one.
TEST(MaterialResolved, SwapListMustPreferAnExactEntryOverAnEarlierWildcard) {
  fo4::test::TempDataDir dir;
  put(dir, k_box_file, bgsm());
  put(dir, "materials/props/rust.bgsm", bgsm());
  put(dir, "materials/props/clean.bgsm", bgsm());
  const auto assets = open_dir(dir);
  const auto loaded = lighting(boxed());
  auto rm = resolve_material(loaded.file, loaded.shape, assets);

  const std::vector<MaterialSubstitution> swaps{{"Props\\*.bgsm", "Props\\Rust.bgsm", std::nullopt},
                                                {"Props\\Box.bgsm", "Props\\Clean.bgsm", std::nullopt}};

  EXPECT_TRUE(apply_material_swap(rm, loaded.file, loaded.shape, assets, std::span<const MaterialSubstitution>(swaps)));
  EXPECT_EQ(rm.material_path, "materials/props/clean.bgsm");
}

}  // namespace test_material_resolved_suite

namespace test_material_folder_suite {

TEST(MaterialFolder, PlansNamesOutsideTheAnsiCodePageAsUtf8) {
  fo4::test::TempDataDir dir;
  const auto folder = dir.path() / std::filesystem::path(u8"\u4F53");
  const auto material = folder / std::filesystem::path(u8"\u4F53.bgsm");
  std::filesystem::create_directories(folder);
  std::ofstream(material, std::ios::binary) << "BGSM";

  const auto result = fo4::material::convert_material_folder(folder, true, true);

  ASSERT_TRUE(result.has_value());
  ASSERT_EQ(result->items.size(), 1U);
  EXPECT_EQ(result->items.front().input, fo4::io::utf8(material));
  EXPECT_EQ(result->items.front().output, fo4::io::utf8(material) + ".json");
}

TEST(MaterialFile, ReadsJsonFormattedBgsmAndBgemWithOptionalBomAndWhitespace) {
  const auto bgsm_bytes = fo4::test::material_bgsm({.version = 20, .emit = true});
  const auto bgsm_expected = fo4::material::read_material_file(bgsm_bytes);
  const std::string bgsm_json = "\xEF\xBB\xBF  \r\n" + fo4::material::to_json(bgsm_expected);
  const std::span<const std::byte> bgsm_span(
      reinterpret_cast<const std::byte*>(bgsm_json.data()), bgsm_json.size());
  const auto bgsm_actual = fo4::material::read_material_file(bgsm_span);
  EXPECT_EQ(bgsm_actual.format, fo4::material::MaterialFormat::bgsm);
  EXPECT_EQ(fo4::material::write_material_file(bgsm_actual), bgsm_bytes);

  const auto bgem_bytes = fo4::test::material_bgem({.version = 22, .glass = true});
  const auto bgem_expected = fo4::material::read_material_file(bgem_bytes);
  const std::string bgem_json = "   " + fo4::material::to_json(bgem_expected);
  const std::span<const std::byte> bgem_span(
      reinterpret_cast<const std::byte*>(bgem_json.data()), bgem_json.size());
  const auto bgem_actual = fo4::material::read_material_file(bgem_span);
  EXPECT_EQ(bgem_actual.format, fo4::material::MaterialFormat::bgem);
  EXPECT_EQ(fo4::material::write_material_file(bgem_actual), bgem_bytes);

  const std::string bad_json = "{not valid json";
  const std::span<const std::byte> bad_span(
      reinterpret_cast<const std::byte*>(bad_json.data()), bad_json.size());
  EXPECT_THROW(fo4::material::read_material_file(bad_span), fo4::parse_error);
}

}  // namespace test_material_folder_suite
