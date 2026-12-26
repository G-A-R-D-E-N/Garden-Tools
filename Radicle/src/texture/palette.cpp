#include "fo4/texture/palette.hpp"

#include "colour_cluster.hpp"

#include <algorithm>
#include <cmath>
#include <stdexcept>
#include <utility>

namespace fo4::texture {
namespace {

constexpr std::uint32_t k_index_values = 256;
constexpr std::uint32_t k_band_margin = 4;

struct ZoneStats {
  std::uint64_t pixels{0};
  std::uint64_t opaque{0};
  std::array<std::uint64_t, 3> opaque_sum{};
  std::array<std::uint64_t, 3> sum{};
  double opaque_low{255.0};
  double opaque_high{0.0};
  double low{255.0};
  double high{0.0};
};

struct Band {
  std::uint8_t id{0};
  std::uint32_t start{0};
  std::uint32_t low{0};
  std::uint32_t high{0};
  double darkest{0.0};
  double brightest{0.0};
  std::array<std::uint8_t, 3> mean{};
};

struct ColumnSum {
  std::array<std::uint64_t, 3> sum{};
  std::uint64_t pixels{0};
};

using Rgb = std::array<std::uint8_t, 3>;

float linear_from_srgb(float value) noexcept {
  const float unit = value / 255.0f;
  return unit <= 0.04045f ? unit / 12.92f : std::pow((unit + 0.055f) / 1.055f, 2.4f);
}

Colour3 oklab(const Colour3& srgb) noexcept {
  const float r = linear_from_srgb(srgb[0]);
  const float g = linear_from_srgb(srgb[1]);
  const float b = linear_from_srgb(srgb[2]);
  const float l = std::cbrt(0.4122214708f * r + 0.5363325363f * g + 0.0514459929f * b);
  const float m = std::cbrt(0.2119034982f * r + 0.6806995451f * g + 0.1073969566f * b);
  const float s = std::cbrt(0.0883024619f * r + 0.2817188376f * g + 0.6299787005f * b);
  return {0.2104542553f * l + 0.7936177850f * m - 0.0040720468f * s,
          1.9779984951f * l - 2.4285922050f * m + 0.4505937099f * s,
          0.0259040371f * l + 0.7827717662f * m - 0.8086757660f * s};
}

Colour3 oklab_of(const std::uint8_t* pixel) noexcept {
  return oklab({static_cast<float>(pixel[0]), static_cast<float>(pixel[1]), static_cast<float>(pixel[2])});
}

double distance_between(const Colour3& a, const Colour3& b) noexcept {
  const double x = a[0] - b[0];
  const double y = a[1] - b[1];
  const double z = a[2] - b[2];
  return std::sqrt(x * x + y * y + z * z);
}

double luminance(const std::uint8_t* pixel) noexcept {
  return 0.2126 * pixel[0] + 0.7152 * pixel[1] + 0.0722 * pixel[2];
}

std::uint32_t column_of(std::uint32_t value, std::uint32_t width) noexcept {
  return std::min(width - 1, value * width / 255);
}

bool unit_value(double value) noexcept { return std::isfinite(value) && value >= 0.0 && value <= 1.0; }

void check_settings(const RgbaImage& source, const PaletteSettings& settings) {
  if (source.width == 0 || source.height == 0 ||
      source.pixels.size() != std::size_t{source.width} * source.height * 4) {
    throw std::invalid_argument("image pixels do not match the image size");
  }
  if (settings.zones < 1 || settings.zones > k_max_palette_zones) {
    throw std::invalid_argument("the zone count must be between 1 and 16");
  }
  if (!unit_value(settings.merge)) throw std::invalid_argument("the merge distance must be between 0 and 1");
  if (settings.gradient_width < 64 || settings.gradient_width > 2048) {
    throw std::invalid_argument("the gradient width must be between 64 and 2048");
  }
  if (settings.row_height < 1 || settings.row_height > 64) {
    throw std::invalid_argument("the row height must be between 1 and 64");
  }
  if (settings.variants.size() > k_max_palette_variants) throw std::invalid_argument("too many palette variants");
  for (const auto& edit : settings.edits) {
    if (edit.zone >= k_max_palette_zones || !unit_value(edit.x) || !unit_value(edit.y) || !unit_value(edit.radius) ||
        !unit_value(edit.tolerance)) {
      throw std::invalid_argument("a zone edit is outside the supported range");
    }
  }
}

void merge_close(const std::vector<ColourPoint>& points, std::vector<Colour3>& centres, double merge) {
  if (centres.empty()) return;
  std::vector<double> weights(centres.size(), 0.0);
  for (const auto& point : points) weights[nearest_centre(point.at, centres)] += point.weight;
  for (std::size_t i = centres.size(); i-- > 0;) {
    if (weights[i] > 0.0) continue;
    centres.erase(centres.begin() + static_cast<std::ptrdiff_t>(i));
    weights.erase(weights.begin() + static_cast<std::ptrdiff_t>(i));
  }
  while (centres.size() > 1) {
    std::size_t first = 0;
    std::size_t second = 1;
    for (std::size_t i = 0; i < centres.size(); ++i) {
      for (std::size_t j = i + 1; j < centres.size(); ++j) {
        if (distance_between(centres[i], centres[j]) < distance_between(centres[first], centres[second])) {
          first = i;
          second = j;
        }
      }
    }
    if (distance_between(centres[first], centres[second]) >= merge) return;
    const double total = weights[first] + weights[second];
    for (std::size_t c = 0; c < 3; ++c) {
      centres[first][c] =
          static_cast<float>((centres[first][c] * weights[first] + centres[second][c] * weights[second]) / total);
    }
    weights[first] = total;
    centres.erase(centres.begin() + static_cast<std::ptrdiff_t>(second));
    weights.erase(weights.begin() + static_cast<std::ptrdiff_t>(second));
  }
}

std::vector<std::uint8_t> cluster_zones(const RgbaImage& source, const PaletteSettings& settings) {
  auto points = colour_points(source, true);
  if (points.empty()) points = colour_points(source, false);
  for (auto& point : points) point.at = oklab(point.at);
  auto centres = cluster_colours(points, settings.zones);
  merge_close(points, centres, settings.merge);
  std::sort(centres.begin(), centres.end(), [](const Colour3& a, const Colour3& b) { return a < b; });

  constexpr std::uint8_t k_unassigned = 0xFF;
  std::vector<std::uint8_t> cache(std::size_t{1} << 24, k_unassigned);
  std::vector<std::uint8_t> zones(source.pixels.size() / 4);
  for (std::size_t i = 0; i < zones.size(); ++i) {
    const auto* pixel = source.pixels.data() + i * 4;
    auto& slot = cache[(std::size_t{pixel[0]} << 16) | (std::size_t{pixel[1]} << 8) | pixel[2]];
    if (slot == k_unassigned) slot = static_cast<std::uint8_t>(nearest_centre(oklab_of(pixel), centres));
    zones[i] = slot;
  }
  return zones;
}

void flood(const RgbaImage& source, std::size_t seed, const PaletteEdit& edit, std::vector<std::uint8_t>& zones) {
  const std::size_t width = source.width;
  const auto wanted = oklab_of(source.pixels.data() + seed * 4);
  const double limit = edit.tolerance + 1e-6;
  std::vector<bool> seen(zones.size(), false);
  std::vector<std::size_t> pending{seed};
  seen[seed] = true;
  const auto visit = [&](std::size_t next) {
    if (seen[next]) return;
    seen[next] = true;
    if (distance_between(oklab_of(source.pixels.data() + next * 4), wanted) <= limit) pending.push_back(next);
  };
  while (!pending.empty()) {
    const auto at = pending.back();
    pending.pop_back();
    zones[at] = edit.zone;
    if (at % width > 0) visit(at - 1);
    if (at % width + 1 < width) visit(at + 1);
    if (at >= width) visit(at - width);
    if (at + width < zones.size()) visit(at + width);
  }
}

void apply_edit(const RgbaImage& source, const std::vector<std::uint8_t>& base, const PaletteEdit& edit,
                std::vector<std::uint8_t>& zones) {
  const auto x = std::min<std::int64_t>(source.width - 1, static_cast<std::int64_t>(edit.x * source.width));
  const auto y = std::min<std::int64_t>(source.height - 1, static_cast<std::int64_t>(edit.y * source.height));
  if (edit.kind == PaletteEdit::Kind::flood) {
    flood(source, static_cast<std::size_t>(y) * source.width + static_cast<std::size_t>(x), edit, zones);
    return;
  }
  const double radius = edit.radius * std::max(source.width, source.height);
  const auto reach = static_cast<std::int64_t>(radius);
  const auto bottom = std::min<std::int64_t>(source.height - 1, y + reach);
  const auto right = std::min<std::int64_t>(source.width - 1, x + reach);
  for (auto row = std::max<std::int64_t>(0, y - reach); row <= bottom; ++row) {
    for (auto column = std::max<std::int64_t>(0, x - reach); column <= right; ++column) {
      const double dx = static_cast<double>(column - x);
      const double dy = static_cast<double>(row - y);
      if (dx * dx + dy * dy > radius * radius) continue;
      const auto at = static_cast<std::size_t>(row) * source.width + static_cast<std::size_t>(column);
      zones[at] = edit.kind == PaletteEdit::Kind::erase ? base[at] : edit.zone;
    }
  }
}

std::array<ZoneStats, k_max_palette_zones> measure_zones(const RgbaImage& source,
                                                         const std::vector<std::uint8_t>& zones) {
  std::array<ZoneStats, k_max_palette_zones> stats{};
  for (std::size_t i = 0; i < zones.size(); ++i) {
    const auto* pixel = source.pixels.data() + i * 4;
    auto& zone = stats[zones[i]];
    const double light = luminance(pixel);
    ++zone.pixels;
    zone.low = std::min(zone.low, light);
    zone.high = std::max(zone.high, light);
    for (std::size_t c = 0; c < 3; ++c) zone.sum[c] += pixel[c];
    if (pixel[3] == 0) continue;
    ++zone.opaque;
    zone.opaque_low = std::min(zone.opaque_low, light);
    zone.opaque_high = std::max(zone.opaque_high, light);
    for (std::size_t c = 0; c < 3; ++c) zone.opaque_sum[c] += pixel[c];
  }
  return stats;
}

std::vector<Band> allocate_bands(const std::array<ZoneStats, k_max_palette_zones>& stats) {
  std::vector<Band> bands;
  for (std::size_t id = 0; id < stats.size(); ++id) {
    const auto& zone = stats[id];
    if (zone.pixels == 0) continue;
    Band band;
    band.id = static_cast<std::uint8_t>(id);
    band.darkest = zone.opaque ? zone.opaque_low : zone.low;
    band.brightest = zone.opaque ? zone.opaque_high : zone.high;
    const auto count = zone.opaque ? zone.opaque : zone.pixels;
    const auto& sum = zone.opaque ? zone.opaque_sum : zone.sum;
    for (std::size_t c = 0; c < 3; ++c) band.mean[c] = static_cast<std::uint8_t>((sum[c] + count / 2) / count);
    bands.push_back(band);
  }
  const auto total = static_cast<std::uint32_t>(bands.size());
  for (std::uint32_t i = 0; i < total; ++i) {
    const std::uint32_t start = i * k_index_values / total;
    const std::uint32_t end = (i + 1) * k_index_values / total - 1;
    const std::uint32_t margin = total == 1 ? 0 : std::min(k_band_margin, (end - start + 1) / 4);
    bands[i].start = start;
    bands[i].low = start + margin;
    bands[i].high = end - margin;
  }
  return bands;
}

Rgb mean_of(const ColumnSum& column) noexcept {
  Rgb mean{};
  for (std::size_t c = 0; c < 3; ++c) {
    mean[c] = static_cast<std::uint8_t>((column.sum[c] + column.pixels / 2) / column.pixels);
  }
  return mean;
}

void fill_band(const std::vector<ColumnSum>& columns, std::uint32_t first, std::uint32_t last, const Rgb& fallback,
               std::vector<Rgb>& row) {
  std::vector<std::uint32_t> known;
  for (auto column = first; column <= last; ++column) {
    if (columns[column].pixels != 0) known.push_back(column);
  }
  std::size_t next = 0;
  for (auto column = first; column <= last; ++column) {
    while (next < known.size() && known[next] < column) ++next;
    if (known.empty()) {
      row[column] = fallback;
    } else if (next == known.size()) {
      row[column] = mean_of(columns[known.back()]);
    } else if (next == 0 || known[next] == column) {
      row[column] = mean_of(columns[known[next]]);
    } else {
      const auto left = mean_of(columns[known[next - 1]]);
      const auto right = mean_of(columns[known[next]]);
      const double t = static_cast<double>(column - known[next - 1]) / (known[next] - known[next - 1]);
      for (std::size_t c = 0; c < 3; ++c) {
        row[column][c] = static_cast<std::uint8_t>(std::lround(left[c] + (right[c] - left[c]) * t));
      }
    }
  }
}

void write_row(RgbaImage& image, std::uint32_t row, std::uint32_t column, const Rgb& colour) noexcept {
  auto* pixel = image.pixels.data() + (std::size_t{row} * image.width + column) * 4;
  std::copy(colour.begin(), colour.end(), pixel);
  pixel[3] = 255;
}

Rgb blend_at(const std::vector<Rgb>& colours, const std::vector<double>& centres, std::uint32_t column) noexcept {
  std::size_t next = 0;
  while (next < centres.size() && centres[next] < column) ++next;
  if (next == 0) return colours.front();
  if (next == centres.size()) return colours.back();
  const double t = (column - centres[next - 1]) / (centres[next] - centres[next - 1]);
  Rgb out{};
  for (std::size_t c = 0; c < 3; ++c) {
    const int left = colours[next - 1][c];
    const int right = colours[next][c];
    out[c] = static_cast<std::uint8_t>(std::lround(left + (right - left) * t));
  }
  return out;
}

}  // namespace

std::array<std::uint8_t, 3> zone_display_colour(std::uint8_t id) noexcept {
  constexpr std::array<Rgb, k_max_palette_zones> k_display{{{230, 25, 75},
                                                            {60, 180, 75},
                                                            {255, 225, 25},
                                                            {0, 130, 200},
                                                            {245, 130, 48},
                                                            {145, 30, 180},
                                                            {70, 240, 240},
                                                            {240, 50, 230},
                                                            {210, 245, 60},
                                                            {250, 190, 212},
                                                            {0, 128, 128},
                                                            {220, 190, 255},
                                                            {170, 110, 40},
                                                            {255, 250, 200},
                                                            {128, 0, 0},
                                                            {0, 0, 128}}};
  return k_display[id % k_max_palette_zones];
}

PaletteTextures generate_palette(const RgbaImage& source, const PaletteSettings& settings) {
  check_settings(source, settings);
  const std::size_t count = std::size_t{source.width} * source.height;
  const auto base = settings.manual ? std::vector<std::uint8_t>(count, 0) : cluster_zones(source, settings);
  auto zones = base;
  for (const auto& edit : settings.edits) apply_edit(source, base, edit, zones);

  const auto stats = measure_zones(source, zones);
  const auto bands = allocate_bands(stats);
  std::array<std::size_t, k_max_palette_zones> band_of{};
  for (std::size_t i = 0; i < bands.size(); ++i) band_of[bands[i].id] = i;

  const std::uint32_t width = settings.gradient_width;
  PaletteTextures out;
  out.remap = {source.width, source.height, std::vector<std::uint8_t>(count * 4)};
  out.zone_map = {source.width, source.height, std::vector<std::uint8_t>(count * 4)};
  std::vector<ColumnSum> opaque(width);
  std::vector<ColumnSum> any(width);
  for (std::size_t i = 0; i < count; ++i) {
    const auto* pixel = source.pixels.data() + i * 4;
    const auto& band = bands[band_of[zones[i]]];
    const double span = band.brightest - band.darkest;
    const double t = span > 0.0 ? std::clamp((luminance(pixel) - band.darkest) / span, 0.0, 1.0) : 0.5;
    const auto index = band.low + static_cast<std::uint32_t>(std::lround(t * (band.high - band.low)));
    auto* remap = out.remap.pixels.data() + i * 4;
    remap[0] = remap[1] = remap[2] = static_cast<std::uint8_t>(index);
    remap[3] = pixel[3];
    const auto colour = zone_display_colour(zones[i]);
    auto* map = out.zone_map.pixels.data() + i * 4;
    std::copy(colour.begin(), colour.end(), map);
    map[3] = 255;

    const auto column = column_of(index, width);
    ++any[column].pixels;
    for (std::size_t c = 0; c < 3; ++c) any[column].sum[c] += pixel[c];
    if (pixel[3] == 0) continue;
    ++opaque[column].pixels;
    for (std::size_t c = 0; c < 3; ++c) opaque[column].sum[c] += pixel[c];
  }
  for (std::uint32_t column = 0; column < width; ++column) {
    if (opaque[column].pixels == 0) opaque[column] = any[column];
  }

  std::vector<Rgb> original(width);
  std::vector<std::size_t> band_at(width, 0);
  std::vector<double> centres;
  for (std::size_t i = 0; i < bands.size(); ++i) {
    const auto first = i == 0 ? 0u : column_of(bands[i].start, width);
    const auto end = i + 1 == bands.size() ? width : column_of(bands[i + 1].start, width);
    const auto last = std::max(first, end - 1);
    fill_band(opaque, first, last, bands[i].mean, original);
    for (auto column = first; column <= last; ++column) band_at[column] = i;
    centres.push_back((first + last) / 2.0);
    const auto& zone = stats[bands[i].id];
    out.zones.push_back({bands[i].id, bands[i].mean, zone.pixels, static_cast<std::uint8_t>(bands[i].low),
                         static_cast<std::uint8_t>(bands[i].high)});
  }

  const auto rows = static_cast<std::uint32_t>(settings.variants.size() + 1);
  const std::uint32_t height = rows * settings.row_height;
  out.gradient = {width, height, std::vector<std::uint8_t>(std::size_t{width} * height * 4)};
  for (std::uint32_t variant = 0; variant < rows; ++variant) {
    out.variant_names.push_back(variant == 0 ? "Original" : settings.variants[variant - 1].name);
    out.scales.push_back((variant + 0.5) / rows);
    std::vector<Rgb> flat;
    for (const auto& band : bands) {
      Rgb colour = band.mean;
      if (variant != 0) colour = settings.variants[variant - 1].colours[band.id].value_or(colour);
      flat.push_back(colour);
    }
    for (std::uint32_t column = 0; column < width; ++column) {
      const auto& band = bands[band_at[column]];
      Rgb colour = original[column];
      if (settings.style == GradientStyle::banded) {
        colour = flat[band_at[column]];
      } else if (settings.style == GradientStyle::smooth) {
        colour = blend_at(flat, centres, column);
      } else if (variant != 0) {
        if (const auto& tint = settings.variants[variant - 1].colours[band.id]) {
          const double ratio = (luminance(colour.data()) + 1.0) / (luminance(band.mean.data()) + 1.0);
          for (std::size_t c = 0; c < 3; ++c) {
            colour[c] = static_cast<std::uint8_t>(std::clamp((*tint)[c] * ratio + 0.5, 0.0, 255.0));
          }
        }
      }
      for (std::uint32_t y = 0; y < settings.row_height; ++y) {
        write_row(out.gradient, variant * settings.row_height + y, column, colour);
      }
    }
  }
  return out;
}

RgbaImage apply_palette(const RgbaImage& remap, const RgbaImage& gradient, double scale) {
  if (remap.pixels.size() != std::size_t{remap.width} * remap.height * 4 || gradient.width == 0 ||
      gradient.height == 0 || gradient.pixels.size() != std::size_t{gradient.width} * gradient.height * 4) {
    throw std::invalid_argument("palette images do not match their sizes");
  }
  const auto row = std::min(gradient.height - 1,
                            static_cast<std::uint32_t>(std::clamp(scale, 0.0, 1.0) * gradient.height));
  RgbaImage out = remap;
  for (std::size_t at = 0; at + 3 < out.pixels.size(); at += 4) {
    const auto column = column_of(out.pixels[at + 1], gradient.width);
    const auto* from = gradient.pixels.data() + (std::size_t{row} * gradient.width + column) * 4;
    std::copy(from, from + 3, out.pixels.data() + at);
  }
  return out;
}

}  // namespace fo4::texture
