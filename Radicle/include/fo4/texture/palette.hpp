#pragma once

#include "fo4/texture/image.hpp"

#include <array>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <vector>

namespace fo4::texture {

inline constexpr std::size_t k_max_palette_zones = 16;
inline constexpr std::size_t k_max_palette_variants = 31;

struct PaletteEdit {
  enum class Kind { brush, flood, erase };
  Kind kind{Kind::brush};
  std::uint8_t zone{0};
  double x{0.0};
  double y{0.0};
  double radius{0.0};
  double tolerance{0.0};
};

struct PaletteVariant {
  std::string name;
  std::array<std::optional<std::array<std::uint8_t, 3>>, k_max_palette_zones> colours{};
};

enum class GradientStyle { shaded, banded, smooth };

struct PaletteSettings {
  bool manual{false};
  GradientStyle style{GradientStyle::shaded};
  unsigned zones{4};
  double merge{0.0};
  std::vector<PaletteEdit> edits;
  std::vector<PaletteVariant> variants;
  std::uint32_t gradient_width{256};
  std::uint32_t row_height{4};
};

struct PaletteZone {
  std::uint8_t id{0};
  std::array<std::uint8_t, 3> colour{};
  std::uint64_t pixels{0};
  std::uint8_t first_index{0};
  std::uint8_t last_index{0};
};

struct PaletteTextures {
  RgbaImage remap;
  RgbaImage gradient;
  RgbaImage zone_map;
  std::vector<PaletteZone> zones;
  std::vector<std::string> variant_names;
  std::vector<double> scales;
};

// Requires 1 <= zones <= 16, 64 <= gradient_width <= 2048, 1 <= row_height <= 64 and at most k_max_palette_variants; throws std::invalid_argument otherwise.
// Invariant: the game reads the palette at u = remap green / 255 and v = the material's grayscale-to-palette scale, so columns follow the remap value and each variant is one row band; row 0 holds the untinted colours (the source shading only for the shaded style).
PaletteTextures generate_palette(const RgbaImage& source, const PaletteSettings& settings);

// Invariant: nearest-texel lookup of the gradient at u = remap green / 255 and v = scale, keeping the remap alpha.
RgbaImage apply_palette(const RgbaImage& remap, const RgbaImage& gradient, double scale);

std::array<std::uint8_t, 3> zone_display_colour(std::uint8_t id) noexcept;

}  // namespace fo4::texture
