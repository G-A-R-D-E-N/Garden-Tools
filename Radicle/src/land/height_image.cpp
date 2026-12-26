#include "fo4/land/height_image.hpp"

#include "fo4/texture/png.hpp"

#include <zlib.h>

#include <algorithm>
#include <array>
#include <cctype>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

namespace fo4::land {
namespace {

constexpr std::array<std::uint8_t, 8> k_signature{137, 80, 78, 71, 13, 10, 26, 10};
constexpr std::uint8_t k_colour_grey = 0;
constexpr std::uint64_t k_max_samples = 16384ull * 16384ull;

void put_u32(std::vector<std::uint8_t>& out, std::uint32_t value) {
  for (int shift = 24; shift >= 0; shift -= 8) out.push_back(static_cast<std::uint8_t>(value >> shift));
}

void put_chunk(std::vector<std::uint8_t>& out, std::string_view type, const std::vector<std::uint8_t>& payload) {
  put_u32(out, static_cast<std::uint32_t>(payload.size()));
  const std::size_t start = out.size();
  out.insert(out.end(), type.begin(), type.end());
  out.insert(out.end(), payload.begin(), payload.end());
  const auto crc = crc32(0L, out.data() + start, static_cast<uInt>(out.size() - start));
  put_u32(out, static_cast<std::uint32_t>(crc));
}

std::vector<std::uint8_t> encode_png(const HeightImage& image) {
  const std::size_t row_bytes = std::size_t{image.width} * 2;
  std::vector<std::uint8_t> scanlines;
  scanlines.reserve((row_bytes + 1) * image.height);
  for (std::size_t y = 0; y < image.height; ++y) {
    scanlines.push_back(0);
    for (std::size_t x = 0; x < image.width; ++x) {
      const auto value = image.samples[y * image.width + x];
      scanlines.push_back(static_cast<std::uint8_t>(value >> 8));
      scanlines.push_back(static_cast<std::uint8_t>(value & 0xFF));
    }
  }
  uLongf packed_size = compressBound(static_cast<uLong>(scanlines.size()));
  std::vector<std::uint8_t> packed(packed_size);
  if (compress2(packed.data(), &packed_size, scanlines.data(), static_cast<uLong>(scanlines.size()), Z_BEST_SPEED) !=
      Z_OK) {
    throw std::runtime_error("PNG: zlib could not compress the heightmap");
  }
  packed.resize(packed_size);
  std::vector<std::uint8_t> header;
  put_u32(header, image.width);
  put_u32(header, image.height);
  header.insert(header.end(), {16, k_colour_grey, 0, 0, 0});
  std::vector<std::uint8_t> png(k_signature.begin(), k_signature.end());
  put_chunk(png, "IHDR", header);
  put_chunk(png, "IDAT", packed);
  put_chunk(png, "IEND", {});
  return png;
}

HeightImageDecode failure(std::string message) { return {std::nullopt, std::move(message)}; }

HeightImageDecode decode_png(std::span<const std::uint8_t> bytes, std::uint64_t max_samples) {
  auto read = texture::read_png(bytes, std::min(k_max_samples, max_samples));
  if (!read.image) return failure(std::move(read.error));
  const auto& png = *read.image;
  if (png.indexed) return failure("Palette PNG heightmaps are not supported");
  const std::size_t count = std::size_t{png.width} * png.height;
  const std::size_t pixel_bytes = std::size_t{png.channels} * (png.depth / 8);
  HeightImage image{png.width, png.height, std::vector<std::uint16_t>(count)};
  for (std::size_t i = 0; i < count; ++i) {
    const auto* pixel = png.rows.data() + i * pixel_bytes;
    image.samples[i] = png.depth == 16 ? static_cast<std::uint16_t>((pixel[0] << 8) | pixel[1])
                                       : static_cast<std::uint16_t>(pixel[0] * 257);
  }
  return {std::move(image), {}};
}

HeightImageDecode decode_raw(std::span<const std::uint8_t> bytes, std::uint32_t raw_width) {
  if (bytes.empty() || bytes.size() % 2 != 0) return failure("A 16-bit RAW heightmap needs an even, non-zero size");
  const std::size_t count = bytes.size() / 2;
  if (count > k_max_samples) return failure("The RAW heightmap is too large");
  std::size_t width = raw_width;
  if (width == 0) {
    width = static_cast<std::size_t>(std::llround(std::sqrt(static_cast<double>(count))));
    if (width * width != count) return failure("The RAW heightmap is not square; give its width");
  }
  if (count % width != 0) return failure("The RAW heightmap size is not a whole number of rows of that width");
  HeightImage image{static_cast<std::uint32_t>(width), static_cast<std::uint32_t>(count / width),
                    std::vector<std::uint16_t>(count)};
  for (std::size_t i = 0; i < count; ++i) {
    image.samples[i] = static_cast<std::uint16_t>(bytes[2 * i] | (bytes[2 * i + 1] << 8));
  }
  return {std::move(image), {}};
}

}  // namespace

std::optional<HeightImageFormat> height_image_format_for(std::string_view path) {
  const auto dot = path.rfind('.');
  if (dot == std::string_view::npos) return std::nullopt;
  std::string extension(path.substr(dot + 1));
  for (auto& c : extension) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
  if (extension == "png") return HeightImageFormat::png16;
  if (extension == "raw" || extension == "r16") return HeightImageFormat::raw16;
  return std::nullopt;
}

std::vector<std::uint8_t> encode_height_image(const HeightImage& image, HeightImageFormat format) {
  if (image.width == 0 || image.height == 0 || image.samples.size() != std::size_t{image.width} * image.height) {
    throw std::invalid_argument("heightmap samples do not match the image size");
  }
  if (format == HeightImageFormat::png16) return encode_png(image);
  std::vector<std::uint8_t> out;
  out.reserve(image.samples.size() * 2);
  for (const auto value : image.samples) {
    out.push_back(static_cast<std::uint8_t>(value & 0xFF));
    out.push_back(static_cast<std::uint8_t>(value >> 8));
  }
  return out;
}

HeightImageDecode decode_height_image(std::span<const std::uint8_t> bytes, HeightImageFormat format,
                                      std::uint32_t raw_width, std::uint64_t max_samples) {
  return format == HeightImageFormat::png16 ? decode_png(bytes, max_samples) : decode_raw(bytes, raw_width);
}

}  // namespace fo4::land
