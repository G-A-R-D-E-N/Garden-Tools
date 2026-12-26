#pragma once

#include "fo4/material/material_file.hpp"
#include "fo4/material/material_ops.hpp"

#include <array>
#include <cstdint>
#include <expected>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace fo4::material {

inline constexpr std::uint32_t k_pbr_bgsm_version = 22;

struct PbrSurface {
  std::string diffuse;
  std::string smooth_spec;
  std::string envmap;
  float smoothness{1.0F};
  float envmap_scale{1.0F};
  bool translucent{false};
  bool emissive_unmasked{false};
};

// Constraint: accepts only a version 2 BGSM that the F4FS format can carry; the error code names why not.
std::expected<PbrSurface, MaterialOpError> pbr_surface(const MaterialFile& source, std::string_view data_path);

// Requires: a source that pbr_surface accepts; the two texture strings are written as given.
MaterialFile upgrade_bgsm_to_v22(const MaterialFile& source, std::string_view reflectance_texture,
                                 std::string_view lighting_texture, bool translucent);

// Invariant: every pixel span is tightly packed RGBA8, and diffuse bytes are sRGB encoded.
bool pbr_gloss_is_flat(std::span<const std::uint8_t> spec);
float pbr_smoothness(float gloss, float material_smoothness) noexcept;
std::vector<std::uint8_t> pbr_lighting_pixels(std::span<const std::uint8_t> spec, float material_smoothness,
                                              bool translucent);
std::vector<std::uint8_t> pbr_constant_lighting(float smoothness, bool translucent);
bool pbr_is_metal_cube(std::string_view envmap_path);
std::optional<std::array<float, 3>> pbr_cube_tint(std::span<const std::uint8_t> cube_pixels);
std::vector<float> pbr_metal_mask(std::span<const std::uint8_t> spec, float envmap_scale);
std::vector<std::uint8_t> pbr_grey_reflectance(std::span<const float> metal);
// Requires: diffuse holds metal.size() pixels; the result is sRGB encoded.
std::vector<std::uint8_t> pbr_tinted_reflectance(std::span<const float> metal, const std::array<float, 3>& tint,
                                                 std::span<const std::uint8_t> diffuse);
std::vector<std::uint8_t> pbr_resample(std::span<const std::uint8_t> pixels, std::uint32_t width, std::uint32_t height,
                                       std::uint32_t new_width, std::uint32_t new_height);

}  // namespace fo4::material
