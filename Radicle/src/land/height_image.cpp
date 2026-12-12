#include "fo4/land/height_image.hpp"

#include <zlib.h>

#include <algorithm>
#include <array>
#include <cctype>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <stdexcept>
#include <string>
#include <vector>

namespace fo4::land {
namespace {

constexpr std::array<std::uint8_t, 8> k_signature{137, 80, 78, 71, 13, 10, 26, 10};
constexpr std::uint8_t k_colour_grey = 0;
constexpr std::uint8_t k_colour_rgb = 2;
constexpr std::uint8_t k_colour_grey_alpha = 4;
constexpr std::uint8_t k_colour_rgba = 6;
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

std::uint32_t read_u32(std::span<const std::uint8_t> bytes, std::size_t at) {
  return (std::uint32_t{bytes[at]} << 24) | (std::uint32_t{bytes[at + 1]} << 16) | (std::uint32_t{bytes[at + 2]} << 8) |
         std::uint32_t{bytes[at + 3]};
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

std::uint8_t paeth(std::uint8_t a, std::uint8_t b, std::uint8_t c) {
  const int p = int{a} + int{b} - int{c};
  const int pa = std::abs(p - int{a});
  const int pb = std::abs(p - int{b});
  const int pc = std::abs(p - int{c});
  if (pa <= pb && pa <= pc) return a;
  return pb <= pc ? b : c;
}

HeightImageDecode failure(std::string message) { return {std::nullopt, std::move(message)}; }

HeightImageDecode decode_png(std::span<const std::uint8_t> bytes) {
  if (bytes.size() < 8 || !std::equal(k_signature.begin(), k_signature.end(), bytes.begin())) {
    return failure("The file is not a PNG image");
  }
  std::uint32_t width = 0;
  std::uint32_t height = 0;
  std::uint8_t depth = 0;
  std::uint8_t colour = 0;
  bool header_seen = false;
  std::vector<std::uint8_t> packed;
  std::size_t at = 8;
  while (at + 12 <= bytes.size()) {
    const auto length = read_u32(bytes, at);
    if (length > bytes.size() - at - 12) return failure("The PNG file is cut short");
    const std::string type(reinterpret_cast<const char*>(bytes.data() + at + 4), 4);
    const auto payload = bytes.subspan(at + 8, length);
    if (type == "IHDR") {
      if (length != 13) return failure("The PNG header is malformed");
      width = read_u32(payload, 0);
      height = read_u32(payload, 4);
      depth = payload[8];
      colour = payload[9];
      if (payload[10] != 0 || payload[11] != 0) return failure("The PNG uses an unknown compression or filter method");
      if (payload[12] != 0) return failure("Interlaced PNG heightmaps are not supported");
      header_seen = true;
    } else if (type == "IDAT") {
      packed.insert(packed.end(), payload.begin(), payload.end());
    } else if (type == "IEND") {
      break;
    }
    at += std::size_t{length} + 12;
  }
  if (!header_seen) return failure("The PNG has no header");
  if (width == 0 || height == 0 || std::uint64_t{width} * height > k_max_samples) {
    return failure("The PNG size is outside the supported range");
  }
  if (depth != 8 && depth != 16) return failure("Only 8-bit and 16-bit PNG heightmaps are supported");
  std::size_t channels = 0;
  switch (colour) {
    case k_colour_grey: channels = 1; break;
    case k_colour_grey_alpha: channels = 2; break;
    case k_colour_rgb: channels = 3; break;
    case k_colour_rgba: channels = 4; break;
    default: return failure("Palette PNG heightmaps are not supported");
  }
  const std::size_t pixel_bytes = channels * (depth / 8);
  const std::size_t row_bytes = pixel_bytes * width;
  std::vector<std::uint8_t> raw((row_bytes + 1) * height);
  uLongf raw_size = static_cast<uLongf>(raw.size());
  if (uncompress(raw.data(), &raw_size, packed.data(), static_cast<uLong>(packed.size())) != Z_OK ||
      raw_size != raw.size()) {
    return failure("The PNG image data could not be decompressed");
  }
  HeightImage image{width, height, std::vector<std::uint16_t>(std::size_t{width} * height)};
  std::vector<std::uint8_t> previous(row_bytes, 0);
  std::vector<std::uint8_t> current(row_bytes, 0);
  for (std::size_t y = 0; y < height; ++y) {
    const auto* line = raw.data() + y * (row_bytes + 1);
    const auto filter = line[0];
    for (std::size_t i = 0; i < row_bytes; ++i) {
      const std::uint8_t value = line[i + 1];
      const std::uint8_t left = i >= pixel_bytes ? current[i - pixel_bytes] : 0;
      const std::uint8_t up = previous[i];
      const std::uint8_t corner = i >= pixel_bytes ? previous[i - pixel_bytes] : 0;
      switch (filter) {
        case 0: current[i] = value; break;
        case 1: current[i] = static_cast<std::uint8_t>(value + left); break;
        case 2: current[i] = static_cast<std::uint8_t>(value + up); break;
        case 3: current[i] = static_cast<std::uint8_t>(value + ((int{left} + int{up}) / 2)); break;
        case 4: current[i] = static_cast<std::uint8_t>(value + paeth(left, up, corner)); break;
        default: return failure("The PNG uses an unknown row filter");
      }
    }
    for (std::size_t x = 0; x < width; ++x) {
      const auto* pixel = current.data() + x * pixel_bytes;
      image.samples[y * width + x] = depth == 16 ? static_cast<std::uint16_t>((pixel[0] << 8) | pixel[1])
                                                 : static_cast<std::uint16_t>(pixel[0] * 257);
    }
    std::swap(previous, current);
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
                                      std::uint32_t raw_width) {
  return format == HeightImageFormat::png16 ? decode_png(bytes) : decode_raw(bytes, raw_width);
}

}  // namespace fo4::land
