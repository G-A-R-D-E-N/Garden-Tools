#pragma once

#include <cstdint>
#include <limits>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace fo4::land {

enum class HeightImageFormat { raw16, png16 };

// Invariant: samples are row-major with row 0 at the north edge, the way an image tool shows a map.
struct HeightImage {
  std::uint32_t width{0};
  std::uint32_t height{0};
  std::vector<std::uint16_t> samples;
};

struct HeightImageDecode {
  std::optional<HeightImage> image;
  std::string error;
};

// Constraint: .png reads and writes PNG; .raw and .r16 read and write headerless little-endian 16-bit samples.
std::optional<HeightImageFormat> height_image_format_for(std::string_view path);

// Requires: samples.size() == width * height and both sides non-zero; throws std::invalid_argument otherwise.
std::vector<std::uint8_t> encode_height_image(const HeightImage& image, HeightImageFormat format);

// Constraint: PNG input may be grey, grey with alpha, RGB or RGBA at 8 or 16 bits, not palette or interlaced; only the first channel is read and 8-bit values are widened to 16 bits.
// Constraint: a raw16 file is square unless raw_width is given; a PNG whose header claims more than max_samples is refused before any allocation.
HeightImageDecode decode_height_image(std::span<const std::uint8_t> bytes, HeightImageFormat format,
                                      std::uint32_t raw_width = 0,
                                      std::uint64_t max_samples = std::numeric_limits<std::uint64_t>::max());

}  // namespace fo4::land
