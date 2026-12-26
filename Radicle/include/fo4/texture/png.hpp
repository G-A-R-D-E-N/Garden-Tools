#pragma once

#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>
#include <string>
#include <vector>

namespace fo4::texture {

struct PngImage {
  std::uint32_t width{0};
  std::uint32_t height{0};
  std::uint8_t channels{0};
  std::uint8_t depth{0};
  std::vector<std::uint8_t> rows;
  bool indexed{false};
};

struct PngRead {
  std::optional<PngImage> image;
  std::string error;
};

bool has_png_signature(std::span<const std::uint8_t> bytes) noexcept;

// Invariant: rows are tightly packed 8 or 16-bit samples (16-bit big-endian); palette and sub-8-bit files are expanded, and a tRNS colour key becomes an alpha channel.
PngRead read_png(std::span<const std::uint8_t> bytes, std::uint64_t max_pixels);

// Requires rgba.size() == width * height * 4; throws std::invalid_argument otherwise and std::runtime_error when zlib fails.
std::vector<std::uint8_t> encode_png_rgba(std::span<const std::uint8_t> rgba, std::uint32_t width, std::uint32_t height);

}  // namespace fo4::texture
