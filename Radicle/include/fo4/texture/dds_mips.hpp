#pragma once

#include <cstdint>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace fo4::texture {

int full_mip_count(int width, int height) noexcept;

struct DdsMipCheck {
  std::string format;
  int width{0};
  int height{0};
  int mip_count{0};
  int expected_mip_count{0};
  bool complete{false};
  bool can_generate{false};
  std::string reason;
  std::vector<std::string> warnings;
};

// Invariant: reads the header only and never changes the file; throws dds_error for a malformed DDS.
DdsMipCheck check_dds_mips(std::span<const std::uint8_t> bytes);

// Requires check_dds_mips(bytes).can_generate; throws dds_error "UnsupportedFormat" otherwise, and for a BC1 top level with alpha below 255.
// Invariant: mip 0 is copied unchanged, the output header is DX10 with tightly packed rows, and the chain is complete down to 1x1.
std::vector<std::uint8_t> generate_dds_mips(std::span<const std::uint8_t> bytes);

// Invariant: true for the formats convert_dds can write: R8G8B8A8_UNORM (28), BC1 (71), BC1 sRGB (72), BC3 (77), BC3 sRGB (78), BC4 (80) and BC5 (83).
bool can_convert_to(std::uint8_t dxgi) noexcept;

// Requires: a 2D DDS that decode_dds_rgba can read and can_convert_to(target); throws dds_error "UnsupportedFormat" otherwise, and for a BC1 target when any texel's alpha is below 255.
// Invariant: the output is a DX10 file in the target format whose full mip chain is box-filtered from the decoded top level; the input's own lower mips are not used.
std::vector<std::uint8_t> convert_dds(std::span<const std::uint8_t> bytes, std::uint8_t target);

// Invariant: returns 0 unless the DDS is an uncompressed 8-bit RGBA or BGRA 2D texture; otherwise BC5 for a name ending in "_n.dds", BC1 when every texel is opaque, and BC3 when any is not, each in its sRGB form (72 or 78) when the source is sRGB.
std::uint8_t suggested_compressed_format(std::span<const std::uint8_t> bytes, std::string_view path);

}  // namespace fo4::texture
