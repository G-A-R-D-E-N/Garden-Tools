#include "fo4/material/material_pbr.hpp"

#include <algorithm>
#include <cctype>
#include <cmath>

namespace fo4::material {
namespace {

constexpr float k_dielectric_f0 = 0.04F;
constexpr float k_metal_f0 = 0.25F;
constexpr double k_flat_gloss_deviation = 0.03;
constexpr float k_neutral_spread = 0.1F;
constexpr float k_min_hue_luminance = 1e-4F;
constexpr std::array<float, 11> k_smoothness_by_gloss{0.059F, 0.159F, 0.251F, 0.351F, 0.429F, 0.512F,
                                                      0.594F, 0.671F, 0.694F, 0.716F, 0.792F};
constexpr std::size_t k_constant_pixels = 16;

std::uint8_t to_byte(float value) {
  return static_cast<std::uint8_t>(std::clamp(value, 0.0F, 1.0F) * 255.0F + 0.5F);
}

float unit(std::uint8_t value) { return static_cast<float>(value) / 255.0F; }

float linear_of(std::uint8_t value) {
  const float c = unit(value);
  return c <= 0.04045F ? c / 12.92F : std::pow((c + 0.055F) / 1.055F, 2.4F);
}

std::uint8_t srgb_of(float linear) {
  const float c = std::clamp(linear, 0.0F, 1.0F);
  return to_byte(c <= 0.0031308F ? c * 12.92F : 1.055F * std::pow(c, 1.0F / 2.4F) - 0.055F);
}

float luminance(const std::array<float, 3>& rgb) {
  return 0.2126F * rgb[0] + 0.7152F * rgb[1] + 0.0722F * rgb[2];
}

void append_pixel(std::vector<std::uint8_t>& out, std::uint8_t r, std::uint8_t g, std::uint8_t b) {
  out.push_back(r);
  out.push_back(g);
  out.push_back(b);
  out.push_back(255);
}

}  // namespace

bool pbr_gloss_is_flat(std::span<const std::uint8_t> spec) {
  const auto count = spec.size() / 4;
  if (count == 0) return true;
  double sum = 0.0;
  double squares = 0.0;
  for (std::size_t i = 0; i < count; ++i) {
    const double gloss = spec[i * 4 + 1] / 255.0;
    sum += gloss;
    squares += gloss * gloss;
  }
  const double mean = sum / static_cast<double>(count);
  const double variance = std::max(0.0, squares / static_cast<double>(count) - mean * mean);
  return std::sqrt(variance) < k_flat_gloss_deviation;
}

float pbr_smoothness(float gloss, float material_smoothness) noexcept {
  if (!std::isfinite(material_smoothness)) material_smoothness = 1.0F;
  const float scaled = std::clamp(gloss * std::clamp(material_smoothness, 0.0F, 1.0F), 0.0F, 1.0F) * 10.0F;
  const auto low = std::min<std::size_t>(static_cast<std::size_t>(scaled), k_smoothness_by_gloss.size() - 2);
  const float t = scaled - static_cast<float>(low);
  return k_smoothness_by_gloss[low] + (k_smoothness_by_gloss[low + 1] - k_smoothness_by_gloss[low]) * t;
}

std::vector<std::uint8_t> pbr_lighting_pixels(std::span<const std::uint8_t> spec, float material_smoothness,
                                              bool translucent) {
  std::vector<std::uint8_t> out;
  out.reserve(spec.size());
  const std::uint8_t subsurface = translucent ? 255 : 0;
  for (std::size_t at = 0; at + 3 < spec.size(); at += 4) {
    append_pixel(out, to_byte(pbr_smoothness(unit(spec[at + 1]), material_smoothness)), 255, subsurface);
  }
  return out;
}

std::vector<std::uint8_t> pbr_constant_lighting(float smoothness, bool translucent) {
  std::vector<std::uint8_t> out;
  for (std::size_t i = 0; i < k_constant_pixels; ++i) {
    append_pixel(out, to_byte(smoothness), 255, translucent ? 255 : 0);
  }
  return out;
}

bool pbr_is_metal_cube(std::string_view envmap_path) {
  std::string name(envmap_path);
  for (auto& ch : name) ch = static_cast<char>(std::tolower(static_cast<unsigned char>(ch)));
  if (name.empty() || name.find("defaultoutside1.dds") != std::string::npos) return false;
  constexpr std::array<std::string_view, 8> k_metal_words{"bronze", "copper", "chrome", "gold",
                                                          "brushed", "metal",  "steel",  "silver"};
  return std::ranges::any_of(k_metal_words, [&](std::string_view word) { return name.find(word) != std::string::npos; });
}

std::optional<std::array<float, 3>> pbr_cube_tint(std::span<const std::uint8_t> cube_pixels) {
  std::array<double, 3> sum{};
  for (std::size_t at = 0; at + 3 < cube_pixels.size(); at += 4) {
    for (std::size_t c = 0; c < 3; ++c) sum[c] += linear_of(cube_pixels[at + c]);
  }
  const double luma = 0.2126 * sum[0] + 0.7152 * sum[1] + 0.0722 * sum[2];
  if (luma <= 0.0) return std::nullopt;
  std::array<float, 3> tint{};
  for (std::size_t c = 0; c < 3; ++c) tint[c] = static_cast<float>(sum[c] / luma);
  const auto [low, high] = std::ranges::minmax(tint);
  if (high - low < k_neutral_spread) return std::nullopt;
  return tint;
}

std::vector<float> pbr_metal_mask(std::span<const std::uint8_t> spec, float envmap_scale) {
  if (!std::isfinite(envmap_scale)) envmap_scale = 1.0F;
  std::vector<float> out;
  out.reserve(spec.size() / 4);
  for (std::size_t at = 0; at + 3 < spec.size(); at += 4) {
    const float gloss = std::min(std::sqrt(std::clamp(unit(spec[at + 1]) - 0.3F, 0.0F, 1.0F)), 1.0F);
    out.push_back(std::clamp(3.0F * unit(spec[at]) * gloss * envmap_scale, 0.0F, 1.0F));
  }
  return out;
}

std::vector<std::uint8_t> pbr_grey_reflectance(std::span<const float> metal) {
  std::vector<std::uint8_t> out;
  out.reserve(metal.size() * 4);
  for (const float share : metal) {
    const auto value = to_byte(k_dielectric_f0 + (k_metal_f0 - k_dielectric_f0) * std::clamp(share, 0.0F, 1.0F));
    append_pixel(out, value, value, value);
  }
  return out;
}

std::vector<std::uint8_t> pbr_tinted_reflectance(std::span<const float> metal, const std::array<float, 3>& tint,
                                                 std::span<const std::uint8_t> diffuse) {
  std::vector<std::uint8_t> out;
  out.reserve(metal.size() * 4);
  for (std::size_t i = 0; i < metal.size() && i * 4 + 3 < diffuse.size(); ++i) {
    std::array<float, 3> hue{};
    for (std::size_t c = 0; c < 3; ++c) hue[c] = tint[c] * linear_of(diffuse[i * 4 + c]);
    const float luma = luminance(hue);
    for (std::size_t c = 0; c < 3; ++c) hue[c] = luma > k_min_hue_luminance ? hue[c] / luma : tint[c];
    const float share = std::clamp(metal[i], 0.0F, 1.0F);
    const auto channel = [&](std::size_t c) {
      return srgb_of(k_dielectric_f0 + (k_metal_f0 * hue[c] - k_dielectric_f0) * share);
    };
    append_pixel(out, channel(0), channel(1), channel(2));
  }
  return out;
}

std::vector<std::uint8_t> pbr_resample(std::span<const std::uint8_t> pixels, std::uint32_t width, std::uint32_t height,
                                       std::uint32_t new_width, std::uint32_t new_height) {
  if (width == new_width && height == new_height) return {pixels.begin(), pixels.end()};
  std::vector<std::uint8_t> out(std::size_t{new_width} * new_height * 4);
  if (width == 0 || height == 0 || pixels.size() < std::size_t{width} * height * 4) return out;
  const auto source_at = [](std::uint32_t index, std::uint32_t size, std::uint32_t new_size) {
    const float at = (static_cast<float>(index) + 0.5F) * static_cast<float>(size) / static_cast<float>(new_size) - 0.5F;
    return std::clamp(at, 0.0F, static_cast<float>(size - 1));
  };
  for (std::uint32_t y = 0; y < new_height; ++y) {
    const float fy = source_at(y, height, new_height);
    const auto y0 = static_cast<std::size_t>(fy);
    const auto y1 = std::min<std::size_t>(y0 + 1, height - 1);
    const float ty = fy - static_cast<float>(y0);
    for (std::uint32_t x = 0; x < new_width; ++x) {
      const float fx = source_at(x, width, new_width);
      const auto x0 = static_cast<std::size_t>(fx);
      const auto x1 = std::min<std::size_t>(x0 + 1, width - 1);
      const float tx = fx - static_cast<float>(x0);
      for (std::size_t c = 0; c < 4; ++c) {
        const auto sample = [&](std::size_t sx, std::size_t sy) {
          return static_cast<float>(pixels[(sy * width + sx) * 4 + c]);
        };
        const float top = sample(x0, y0) + (sample(x1, y0) - sample(x0, y0)) * tx;
        const float bottom = sample(x0, y1) + (sample(x1, y1) - sample(x0, y1)) * tx;
        out[(std::size_t{y} * new_width + x) * 4 + c] = static_cast<std::uint8_t>(top + (bottom - top) * ty + 0.5F);
      }
    }
  }
  return out;
}

}  // namespace fo4::material
