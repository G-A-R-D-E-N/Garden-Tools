#include "fo4/texture/image.hpp"

#include "colour_cluster.hpp"
#include "dds_internal.hpp"
#include "fo4/texture/dds.hpp"
#include "fo4/texture/dds_mips.hpp"
#include "fo4/texture/png.hpp"

#include <algorithm>
#include <cmath>
#include <numbers>
#include <stdexcept>
#include <string>
#include <utility>

namespace fo4::texture {
namespace {

constexpr std::size_t k_rgb_values = std::size_t{1} << 24;

struct Taps {
  std::size_t first{0};
  std::vector<float> weights;
};

void check_size(std::int64_t width, std::int64_t height) {
  if (width <= 0 || height <= 0 || static_cast<std::uint64_t>(width) > k_max_image_pixels ||
      static_cast<std::uint64_t>(height) > k_max_image_pixels / static_cast<std::uint64_t>(width)) {
    throw dds_error{"TooLarge", "The image size is outside the supported range."};
  }
}

void check_pixels(const RgbaImage& image) {
  if (image.width == 0 || image.height == 0 ||
      image.pixels.size() != std::size_t{image.width} * image.height * 4) {
    throw std::invalid_argument("image pixels do not match the image size");
  }
}

std::size_t rgb_key(const std::uint8_t* pixel) noexcept {
  return (std::size_t{pixel[0]} << 16) | (std::size_t{pixel[1]} << 8) | pixel[2];
}

SourceImage load_png(std::span<const std::uint8_t> bytes) {
  auto read = read_png(bytes, k_max_image_pixels);
  if (!read.image) throw dds_error{"InvalidImage", read.error};
  const auto& png = *read.image;
  SourceImage source;
  source.image.width = png.width;
  source.image.height = png.height;
  const std::size_t count = std::size_t{png.width} * png.height;
  const std::size_t sample = png.depth / 8;
  const std::size_t stride = sample * png.channels;
  source.image.pixels.resize(count * 4);
  for (std::size_t i = 0; i < count; ++i) {
    const auto* from = png.rows.data() + i * stride;
    auto* to = source.image.pixels.data() + i * 4;
    const bool grey = png.channels < 3;
    to[0] = from[0];
    to[1] = grey ? from[0] : from[sample];
    to[2] = grey ? from[0] : from[sample * 2];
    to[3] = png.channels == 2 ? from[sample] : png.channels == 4 ? from[sample * 3] : std::uint8_t{255};
  }
  return source;
}

double filter_support(ResizeFilter filter) noexcept {
  if (filter == ResizeFilter::box) return 0.5;
  return filter == ResizeFilter::bilinear ? 1.0 : 3.0;
}

double filter_weight(ResizeFilter filter, double x) noexcept {
  if (filter == ResizeFilter::box) return x >= -0.5 && x < 0.5 ? 1.0 : 0.0;
  const double distance = std::abs(x);
  if (filter == ResizeFilter::bilinear) return std::max(0.0, 1.0 - distance);
  if (distance < 1e-9) return 1.0;
  if (distance >= 3.0) return 0.0;
  const double angle = std::numbers::pi * distance;
  return 3.0 * std::sin(angle) * std::sin(angle / 3.0) / (angle * angle);
}

std::vector<Taps> filter_taps(std::uint32_t source, std::uint32_t target, ResizeFilter filter) {
  const double scale = static_cast<double>(source) / target;
  const double stretch = std::max(1.0, scale);
  const double reach = filter_support(filter) * stretch;
  const auto last = static_cast<std::int64_t>(source) - 1;
  std::vector<Taps> taps(target);
  for (std::uint32_t i = 0; i < target; ++i) {
    const double centre = (i + 0.5) * scale;
    const auto nearest = std::clamp(static_cast<std::int64_t>(std::floor(centre)), std::int64_t{0}, last);
    auto& tap = taps[i];
    if (filter == ResizeFilter::nearest) {
      tap = {static_cast<std::size_t>(nearest), {1.0f}};
      continue;
    }
    const auto low = static_cast<std::int64_t>(std::floor(centre - reach));
    const auto high = static_cast<std::int64_t>(std::ceil(centre + reach));
    const auto first = std::clamp(low, std::int64_t{0}, last);
    tap.first = static_cast<std::size_t>(first);
    tap.weights.assign(static_cast<std::size_t>(std::clamp(high, std::int64_t{0}, last) - first + 1), 0.0f);
    double total = 0.0;
    for (auto j = low; j <= high; ++j) {
      const double weight = filter_weight(filter, (static_cast<double>(j) + 0.5 - centre) / stretch);
      tap.weights[static_cast<std::size_t>(std::clamp(j, std::int64_t{0}, last) - first)] += static_cast<float>(weight);
      total += weight;
    }
    if (std::abs(total) < 1e-9) {
      tap = {static_cast<std::size_t>(nearest), {1.0f}};
      continue;
    }
    for (auto& weight : tap.weights) weight = static_cast<float>(weight / total);
  }
  return taps;
}

std::vector<std::uint8_t> encode_surface(const RgbaImage& image, std::uint8_t dxgi, int alpha_cutoff) {
  const int width = static_cast<int>(image.width);
  const int height = static_cast<int>(image.height);
  switch (dxgi) {
    case 71: case 72: return encode_bc1(image.pixels, width, height, alpha_cutoff);
    case 77: case 78: return encode_bc3(image.pixels, width, height);
    case 80: return encode_bc4(image.pixels, width, height);
    case 83: return encode_bc5(image.pixels, width, height);
    case 98: case 99: return encode_bc7(image.pixels, width, height);
    default: return image.pixels;
  }
}

}  // namespace

SourceImage load_image(std::span<const std::uint8_t> bytes) {
  if (has_png_signature(bytes)) return load_png(bytes);
  const auto info = read_dds(bytes);
  if (info.is_cube_map || info.face_count() > 1 || info.depth > 1) {
    throw dds_error{"UnsupportedFormat", "DDS: only plain 2D textures are supported."};
  }
  check_size(info.width, info.height);
  SourceImage source;
  source.dxgi = info.dxgi_format();
  source.mip_count = std::max(1, info.mip_count);
  source.image.pixels = decode_dds_rgba(bytes, 0, false, source.image.width, source.image.height);
  if (source.image.pixels.empty()) throw dds_error{"UnsupportedFormat", "DDS: the texture cannot be decoded."};
  return source;
}

RgbaImage resize_image(const RgbaImage& source, std::uint32_t width, std::uint32_t height, ResizeFilter filter) {
  check_pixels(source);
  check_size(width, height);
  if (width == source.width && height == source.height) return source;
  const auto columns = filter_taps(source.width, width, filter);
  const auto rows = filter_taps(source.height, height, filter);
  const std::size_t wide_row = std::size_t{width} * 4;
  std::vector<float> wide(wide_row * source.height, 0.0f);
  for (std::size_t y = 0; y < source.height; ++y) {
    const auto* from = source.pixels.data() + y * source.width * 4;
    auto* to = wide.data() + y * wide_row;
    for (std::size_t x = 0; x < width; ++x) {
      const auto& tap = columns[x];
      for (std::size_t k = 0; k < tap.weights.size(); ++k) {
        for (std::size_t c = 0; c < 4; ++c) to[x * 4 + c] += tap.weights[k] * from[(tap.first + k) * 4 + c];
      }
    }
  }
  RgbaImage out{width, height, std::vector<std::uint8_t>(wide_row * height)};
  std::vector<float> line(wide_row);
  for (std::size_t y = 0; y < height; ++y) {
    const auto& tap = rows[y];
    std::fill(line.begin(), line.end(), 0.0f);
    for (std::size_t k = 0; k < tap.weights.size(); ++k) {
      const auto* from = wide.data() + (tap.first + k) * wide_row;
      for (std::size_t i = 0; i < wide_row; ++i) line[i] += tap.weights[k] * from[i];
    }
    for (std::size_t i = 0; i < wide_row; ++i) {
      out.pixels[y * wide_row + i] = static_cast<std::uint8_t>(std::clamp(line[i] + 0.5f, 0.0f, 255.0f));
    }
  }
  return out;
}

std::size_t count_colours(const RgbaImage& image) {
  std::vector<bool> seen(k_rgb_values, false);
  std::size_t count = 0;
  for (std::size_t at = 0; at + 3 < image.pixels.size(); at += 4) {
    const auto key = rgb_key(image.pixels.data() + at);
    if (seen[key]) continue;
    seen[key] = true;
    ++count;
  }
  return count;
}

RgbaImage quantize_image(const RgbaImage& source, unsigned colours) {
  check_pixels(source);
  if (colours < 2 || colours > 256) throw std::invalid_argument("the colour count must be between 2 and 256");
  if (count_colours(source) <= colours) return source;
  const auto centres = cluster_colours(colour_points(source, false), colours);
  std::vector<std::array<std::uint8_t, 3>> palette(centres.size());
  for (std::size_t i = 0; i < centres.size(); ++i) {
    for (std::size_t c = 0; c < 3; ++c) {
      palette[i][c] = static_cast<std::uint8_t>(std::clamp(centres[i][c] + 0.5f, 0.0f, 255.0f));
    }
  }
  constexpr std::uint16_t k_unmapped = 0xFFFF;
  std::vector<std::uint16_t> mapped(k_rgb_values, k_unmapped);
  RgbaImage out = source;
  for (std::size_t at = 0; at + 3 < out.pixels.size(); at += 4) {
    auto* pixel = out.pixels.data() + at;
    auto& slot = mapped[rgb_key(pixel)];
    if (slot == k_unmapped) {
      const Colour3 colour{static_cast<float>(pixel[0]), static_cast<float>(pixel[1]), static_cast<float>(pixel[2])};
      slot = static_cast<std::uint16_t>(nearest_centre(colour, centres));
    }
    std::copy(palette[slot].begin(), palette[slot].end(), pixel);
  }
  return out;
}

ColourTally::ColourTally() : counts_(k_rgb_values, 0) {}

void ColourTally::add(const RgbaImage& image) {
  for (std::size_t at = 0; at + 3 < image.pixels.size(); at += 4) {
    const auto* pixel = image.pixels.data() + at;
    ++counts_[rgb_key(pixel)];
    for (std::size_t c = 0; c < 3; ++c) sum_[c] += pixel[c];
    ++pixels_;
    if (pixel[3] == 0) {
      ++transparent_;
    } else if (pixel[3] < 255) {
      ++translucent_;
    }
  }
}

ColourReport ColourTally::report(std::size_t top) const {
  ColourReport report;
  report.pixels = pixels_;
  report.transparent_pixels = transparent_;
  report.translucent_pixels = translucent_;
  if (pixels_ == 0) return report;
  for (std::size_t c = 0; c < 3; ++c) report.average[c] = static_cast<std::uint8_t>((sum_[c] + pixels_ / 2) / pixels_);
  std::vector<std::pair<std::uint64_t, std::uint32_t>> used;
  for (std::size_t key = 0; key < counts_.size(); ++key) {
    if (counts_[key] != 0) used.emplace_back(counts_[key], static_cast<std::uint32_t>(key));
  }
  report.unique_colours = used.size();
  const auto kept = std::min(top, used.size());
  std::partial_sort(used.begin(), used.begin() + static_cast<std::ptrdiff_t>(kept), used.end(),
                    [](const auto& a, const auto& b) {
                      return a.first != b.first ? a.first > b.first : a.second < b.second;
                    });
  for (std::size_t i = 0; i < kept; ++i) {
    const auto key = used[i].second;
    report.top.push_back({{static_cast<std::uint8_t>(key >> 16), static_cast<std::uint8_t>(key >> 8),
                           static_cast<std::uint8_t>(key)},
                          used[i].first});
  }
  return report;
}

bool is_opaque(const RgbaImage& image) noexcept {
  for (std::size_t at = 3; at < image.pixels.size(); at += 4) {
    if (image.pixels[at] < 255) return false;
  }
  return true;
}

std::uint8_t matching_output_format(std::uint8_t source_dxgi, bool opaque) noexcept {
  switch (source_dxgi) {
    case 0: return opaque ? 71 : 77;
    case 28: case 65: case 85: case 86: case 87: case 88: case 115: case k_dxgi_bgr8: case k_dxgi_rgb8: return 28;
    case 29: case 91: case 93: return 29;
    case 49: case 83: return 83;
    case 61: case 80: return 80;
    case 71: return 71;
    case 72: return 72;
    case 74: case 77: return 77;
    case 75: case 78: return 78;
    case 98: return 98;
    case 99: return 99;
    default: return 0;
  }
}

bool can_write_dds(std::uint8_t dxgi) noexcept { return dxgi == 29 || dxgi == 98 || dxgi == 99 || can_convert_to(dxgi); }

std::vector<std::uint8_t> write_dds(const RgbaImage& image, std::uint8_t dxgi, bool mips, bool cutout) {
  check_pixels(image);
  const auto format = lookup_format(dxgi);
  if (!can_write_dds(dxgi) || !format) {
    throw dds_error{"UnsupportedFormat", "DDS: format " + std::to_string(dxgi) + " cannot be written in process."};
  }
  const bool bc1 = dxgi == 71 || dxgi == 72;
  const bool opaque = !bc1 || is_opaque(image);
  if (!opaque && !cutout) throw dds_error{"UnsupportedFormat", "DDS: BC1 cannot hold transparent texels."};

  DdsInfo info;
  info.width = static_cast<int>(image.width);
  info.height = static_cast<int>(image.height);
  info.mip_count = mips ? full_mip_count(info.width, info.height) : 1;
  info.array_size = 1;
  info.depth = 1;
  info.format = *format;
  auto file = build_dds_header(info);

  RgbaImage level = image;
  for (int mip = 0; mip < info.mip_count; ++mip) {
    if (mip > 0) {
      level = resize_image(level, std::max(1u, level.width / 2), std::max(1u, level.height / 2), ResizeFilter::box);
    }
    const auto surface = encode_surface(level, dxgi, opaque ? 0 : 128);
    file.insert(file.end(), surface.begin(), surface.end());
  }
  return file;
}

}  // namespace fo4::texture
