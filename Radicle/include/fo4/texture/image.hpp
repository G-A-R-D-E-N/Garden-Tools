#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <span>
#include <vector>

namespace fo4::texture {

inline constexpr std::uint64_t k_max_image_pixels = 8192ull * 8192ull;

struct RgbaImage {
  std::uint32_t width{0};
  std::uint32_t height{0};
  std::vector<std::uint8_t> pixels;
};

struct SourceImage {
  RgbaImage image;
  std::uint8_t dxgi{0};
  int mip_count{1};
};

// Invariant: reads mip 0 of a plain 2D DDS (dxgi set) or a PNG (dxgi 0); throws dds_error for anything else or above k_max_image_pixels.
SourceImage load_image(std::span<const std::uint8_t> bytes);

enum class ResizeFilter { nearest, box, bilinear, lanczos };

// Invariant: filters each stored channel on its own, with no gamma conversion and no alpha premultiply.
RgbaImage resize_image(const RgbaImage& source, std::uint32_t width, std::uint32_t height, ResizeFilter filter);

// Requires 2 <= colours <= 256. Invariant: the output holds at most `colours` RGB values and the source alpha unchanged.
RgbaImage quantize_image(const RgbaImage& source, unsigned colours);

std::size_t count_colours(const RgbaImage& image);

struct ColourCount {
  std::array<std::uint8_t, 3> rgb{};
  std::uint64_t pixels{0};
};

struct ColourReport {
  std::uint64_t pixels{0};
  std::uint64_t unique_colours{0};
  std::uint64_t transparent_pixels{0};
  std::uint64_t translucent_pixels{0};
  std::array<std::uint8_t, 3> average{};
  std::vector<ColourCount> top;
};

class ColourTally {
 public:
  ColourTally();
  void add(const RgbaImage& image);
  ColourReport report(std::size_t top) const;

 private:
  std::vector<std::uint64_t> counts_;
  std::array<std::uint64_t, 3> sum_{};
  std::uint64_t pixels_{0};
  std::uint64_t transparent_{0};
  std::uint64_t translucent_{0};
};

bool is_opaque(const RgbaImage& image) noexcept;

// Invariant: returns 0 for a source format that cannot be rewritten without losing data (float, signed BC, BC6H).
std::uint8_t matching_output_format(std::uint8_t source_dxgi, bool opaque) noexcept;

bool can_write_dds(std::uint8_t dxgi) noexcept;

// Requires can_write_dds(dxgi); with BC1 a texel with alpha below 255 is cut out at 128 when cutout is set and refused otherwise.
std::vector<std::uint8_t> write_dds(const RgbaImage& image, std::uint8_t dxgi, bool mips, bool cutout);

}  // namespace fo4::texture
