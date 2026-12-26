#include "fo4/texture/dds.hpp"
#include "dds_internal.hpp"
#include <algorithm>
#include <bit>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <limits>
#include <stdexcept>
#include <string>
#include "fo4/texture/dds_mips.hpp"
#include <string_view>
#include <vector>
#include "fo4/texture/png.hpp"
#include <zlib.h>
#include <array>
#include <span>

namespace fo4::texture {
namespace {

bool is_uncompressed(std::uint8_t dxgi) {
  switch (dxgi) {
    case 28:
    case 29:
    case 87:
    case 88:
    case 91:
    case 93:
    case 49:
    case 61:
    case 65:
    case 85:
    case 86:
    case 115:
    case k_dxgi_bgr8:
    case k_dxgi_rgb8:
      return true;
    default:
      return false;
  }
}

bool is_unsigned_bc5(std::uint8_t dxgi) {
  return dxgi == 82 || dxgi == 83;
}

// Invariant: only signed BC4 and BC5 (dxgi 81 and 84) change; every other format stays as stored.
void unsign_rgtc(std::vector<std::uint8_t>& blocks, const DdsInfo& info) {
  const auto dxgi = info.dxgi_format();
  if (dxgi != 81 && dxgi != 84) return;
  const auto stride = static_cast<std::size_t>(info.format.block_bytes);
  const auto flip = [](std::uint8_t& value) {
    int signed_value = static_cast<std::int8_t>(value);
    if (signed_value == -128) signed_value = -127;
    value = static_cast<std::uint8_t>(signed_value + 128);
  };
  for (std::size_t at = 0; at + stride <= blocks.size(); at += stride) {
    flip(blocks[at]);
    flip(blocks[at + 1]);
    if (stride == 16) {
      flip(blocks[at + 8]);
      flip(blocks[at + 9]);
    }
  }
}

void reconstruct_z(std::span<std::uint8_t> rgba) {
  for (std::size_t i = 0; i < rgba.size(); i += 4) {
    const auto x = rgba[i] / 255.0 * 2.0 - 1.0;
    const auto y = rgba[i + 1] / 255.0 * 2.0 - 1.0;
    const auto z = std::sqrt(std::max(0.0, 1.0 - x * x - y * y));
    rgba[i + 2] = static_cast<std::uint8_t>(std::clamp(std::lround((z + 1.0) * 0.5 * 255.0), 0L, 255L));
  }
}

void unpack(std::span<const std::uint8_t> surface,
            std::span<std::uint8_t> rgba,
            std::uint8_t dxgi,
            int width,
            int height,
            int stride,
            int row_pitch) {
  const auto pixels = static_cast<std::int64_t>(width) * static_cast<std::int64_t>(height);
  for (std::int64_t i = 0; i < pixels; ++i) {
    const auto row = static_cast<std::size_t>(i / width);
    const auto s = row * row_pitch + static_cast<std::size_t>(i % width) * stride;
    const auto d = static_cast<std::size_t>(i) * 4;
    switch (dxgi) {
      case 28:
      case 29:
        rgba[d] = surface[s];
        rgba[d + 1] = surface[s + 1];
        rgba[d + 2] = surface[s + 2];
        rgba[d + 3] = surface[s + 3];
        break;
      case 87:
      case 91:
        rgba[d] = surface[s + 2];
        rgba[d + 1] = surface[s + 1];
        rgba[d + 2] = surface[s];
        rgba[d + 3] = surface[s + 3];
        break;
      case 88:
      case 93:
        rgba[d] = surface[s + 2];
        rgba[d + 1] = surface[s + 1];
        rgba[d + 2] = surface[s];
        rgba[d + 3] = 255;
        break;
      case 49:
        rgba[d] = surface[s];
        rgba[d + 1] = surface[s + 1];
        rgba[d + 2] = 0;
        rgba[d + 3] = 255;
        break;
      case k_dxgi_bgr8:
        rgba[d] = surface[s + 2];
        rgba[d + 1] = surface[s + 1];
        rgba[d + 2] = surface[s];
        rgba[d + 3] = 255;
        break;
      case k_dxgi_rgb8:
        rgba[d] = surface[s];
        rgba[d + 1] = surface[s + 1];
        rgba[d + 2] = surface[s + 2];
        rgba[d + 3] = 255;
        break;
      case 61:
        rgba[d] = rgba[d + 1] = rgba[d + 2] = surface[s];
        rgba[d + 3] = 255;
        break;
      case 65:
        rgba[d] = rgba[d + 1] = rgba[d + 2] = 0;
        rgba[d + 3] = surface[s];
        break;
      case 85: {
        const auto value = static_cast<int>(surface[s]) | (static_cast<int>(surface[s + 1]) << 8);
        const auto r5 = (value >> 11) & 0x1F;
        const auto g6 = (value >> 5) & 0x3F;
        const auto b5 = value & 0x1F;
        rgba[d] = static_cast<std::uint8_t>((r5 * 527 + 23) >> 6);
        rgba[d + 1] = static_cast<std::uint8_t>((g6 * 259 + 33) >> 6);
        rgba[d + 2] = static_cast<std::uint8_t>((b5 * 527 + 23) >> 6);
        rgba[d + 3] = 255;
        break;
      }
      case 86: {
        const auto value = static_cast<int>(surface[s]) | (static_cast<int>(surface[s + 1]) << 8);
        const auto r5 = (value >> 10) & 0x1F;
        const auto g5 = (value >> 5) & 0x1F;
        const auto b5 = value & 0x1F;
        rgba[d] = static_cast<std::uint8_t>((r5 * 527 + 23) >> 6);
        rgba[d + 1] = static_cast<std::uint8_t>((g5 * 527 + 23) >> 6);
        rgba[d + 2] = static_cast<std::uint8_t>((b5 * 527 + 23) >> 6);
        rgba[d + 3] = static_cast<std::uint8_t>((value & 0x8000) != 0 ? 255 : 0);
        break;
      }
      case 115: {
        const auto value = static_cast<int>(surface[s]) | (static_cast<int>(surface[s + 1]) << 8);
        rgba[d] = static_cast<std::uint8_t>(((value >> 8) & 0xF) * 17);
        rgba[d + 1] = static_cast<std::uint8_t>(((value >> 4) & 0xF) * 17);
        rgba[d + 2] = static_cast<std::uint8_t>((value & 0xF) * 17);
        rgba[d + 3] = static_cast<std::uint8_t>(((value >> 12) & 0xF) * 17);
        break;
      }
      default:
        throw dds_error{"UnsupportedFormat",
                        "DXGI format " + std::to_string(dxgi) +
                            " is not an uncompressed layout this decoder unpacks."};
    }
  }
}

}

bool is_bc5(std::span<const std::uint8_t> bytes) noexcept {
  try {
    const auto dxgi = read_dds(bytes).dxgi_format();
    return is_unsigned_bc5(dxgi);
  } catch (...) {
    return false;
  }
}

std::vector<std::uint8_t> decode_dds_rgba(std::span<const std::uint8_t> bytes,
                                          std::uint32_t mip,
                                          bool reconstruct_z_value,
                                          std::uint32_t& width,
                                          std::uint32_t& height) {
  return decode_dds_rgba(bytes, 0, mip, reconstruct_z_value, width, height);
}

std::vector<std::uint8_t> decode_dds_rgba(std::span<const std::uint8_t> bytes,
                                          std::uint32_t face,
                                          std::uint32_t mip,
                                          bool reconstruct_z_value,
                                          std::uint32_t& width,
                                          std::uint32_t& height) {
  const auto info = read_dds(bytes);
  if (reconstruct_z_value && !is_unsigned_bc5(info.dxgi_format())) {
    throw std::invalid_argument("DDS: reconstruct_z needs an unsigned BC5 normal map, not " +
                                std::string(info.format.name) + ".");
  }
  if (face >= static_cast<std::uint32_t>(info.face_count())) {
    throw dds_error{"InvalidDds",
                    "DDS: face " + std::to_string(face) + " was requested but the file holds " +
                        std::to_string(info.face_count()) + "."};
  }
  if (mip >= static_cast<std::uint32_t>(info.mip_count)) {
    throw dds_error{"InvalidDds",
                    "DDS: mip " + std::to_string(mip) + " was requested but the file holds " +
                        std::to_string(info.mip_count) + "."};
  }
  const auto shift = std::min<std::uint32_t>(mip, 31U);
  width = static_cast<std::uint32_t>(std::max(1, info.width >> shift));
  height = static_cast<std::uint32_t>(std::max(1, info.height >> shift));

  const auto surface_length = info.mip_size(mip);
  const auto face_start = info.face_offset(face);
  const auto mip_start = info.mip_offset(mip);
  constexpr auto k_int64_max = std::numeric_limits<std::int64_t>::max();
  // Invariant: data_offset + face_start + mip_start + surface_length must stay below 2^63.
  if (face_start > k_int64_max - info.data_offset || mip_start > k_int64_max - info.data_offset - face_start ||
      surface_length > k_int64_max - info.data_offset - face_start - mip_start) {
    throw dds_error{"InvalidDds", "DDS: face " + std::to_string(face) + " mip " + std::to_string(mip) +
                                      " starts past 2^63 bytes."};
  }
  const auto surface_start = static_cast<std::int64_t>(info.data_offset) + face_start + mip_start;
  if (surface_start < 0 ||
      bytes.size() < static_cast<std::size_t>(surface_start) + static_cast<std::size_t>(surface_length)) {
    throw dds_error{"InvalidDds",
                    "DDS: file is " + std::to_string(bytes.size()) + " bytes; mip " + std::to_string(mip) +
                        " alone ends at " + std::to_string(surface_start + surface_length) + "."};
  }
  const auto surface = bytes.subspan(static_cast<std::size_t>(surface_start),
                                     static_cast<std::size_t>(surface_length));

  const auto pixels = static_cast<std::int64_t>(width) * static_cast<std::int64_t>(height);
  if (pixels * 4 > std::numeric_limits<int>::max()) {
    throw dds_error{"TooLarge",
                    "DDS: " + std::to_string(width) + "x" + std::to_string(height) +
                        " is too large to decode into one buffer."};
  }
  std::vector<std::uint8_t> rgba(static_cast<std::size_t>(pixels) * 4);

  if (can_decode_block_format(info.dxgi_format())) {
    rgba = decode_block_format(surface, info.dxgi_format(), static_cast<int>(width), static_cast<int>(height));
  } else if (is_uncompressed(info.dxgi_format())) {
    unpack(surface, rgba, info.dxgi_format(), static_cast<int>(width), static_cast<int>(height),
           info.format.pixel_bytes, info.mip_row_pitch(mip));
  } else {
    throw dds_error{"UnsupportedFormat",
                    "DDS: " + std::string(info.format.name) + " cannot be decoded in process."};
  }

  if (reconstruct_z_value) reconstruct_z(rgba);
  return rgba;
}

std::vector<std::uint8_t> read_dds_block_chain(std::span<const std::uint8_t> bytes,
                                               std::uint32_t face,
                                               std::uint32_t first_mip,
                                               std::uint32_t mip_count,
                                               bool unsigned_rgtc) {
  const auto info = read_dds(bytes);
  if (!info.format.is_block_compressed()) {
    throw dds_error{"UnsupportedFormat", "DDS: " + std::string(info.format.name) + " is not block compressed."};
  }
  if (face >= static_cast<std::uint32_t>(info.face_count())) {
    throw dds_error{"InvalidDds", "DDS: face " + std::to_string(face) + " was requested but the file holds " +
                                      std::to_string(info.face_count()) + "."};
  }
  const auto stored = static_cast<std::uint32_t>(std::max(0, info.mip_count));
  if (mip_count == 0 || first_mip >= stored || mip_count > stored - first_mip) {
    throw dds_error{"InvalidDds", "DDS: mips " + std::to_string(first_mip) + " for " + std::to_string(mip_count) +
                                      " were requested but the file holds " + std::to_string(stored) + "."};
  }
  const auto chain_start = info.mip_offset(first_mip);
  const auto chain_length = info.mip_offset(first_mip + mip_count) - chain_start;
  const auto face_start = info.face_offset(face);
  constexpr auto k_int64_max = std::numeric_limits<std::int64_t>::max();
  // Invariant: data_offset + face_start + chain_start + chain_length must stay below 2^63.
  if (face_start > k_int64_max - info.data_offset || chain_start > k_int64_max - info.data_offset - face_start ||
      chain_length > k_int64_max - info.data_offset - face_start - chain_start) {
    throw dds_error{"InvalidDds", "DDS: face " + std::to_string(face) + " starts past 2^63 bytes."};
  }
  const auto start = static_cast<std::int64_t>(info.data_offset) + face_start + chain_start;
  if (start < 0 || chain_length < 0 ||
      bytes.size() < static_cast<std::size_t>(start) + static_cast<std::size_t>(chain_length)) {
    throw dds_error{"InvalidDds", "DDS: file is " + std::to_string(bytes.size()) + " bytes; mips " +
                                      std::to_string(first_mip) + " for " + std::to_string(mip_count) +
                                      " end at " + std::to_string(start + chain_length) + "."};
  }
  const auto begin = bytes.begin() + static_cast<std::ptrdiff_t>(start);
  std::vector<std::uint8_t> blocks(begin, begin + static_cast<std::ptrdiff_t>(chain_length));

  if (unsigned_rgtc) unsign_rgtc(blocks, info);
  return blocks;
}

std::vector<std::uint8_t> read_dds_face_blocks(std::span<const std::uint8_t> bytes,
                                               std::uint32_t face,
                                               std::uint32_t mips_per_face,
                                               std::uint32_t mip_count,
                                               bool unsigned_rgtc) {
  const auto info = read_dds(bytes);
  if (!info.format.is_block_compressed()) {
    throw dds_error{"UnsupportedFormat", "DDS: " + std::string(info.format.name) + " is not block compressed."};
  }
  const auto full_chain =
      static_cast<std::uint32_t>(std::bit_width(static_cast<unsigned>(std::max(info.width, info.height))));
  if (mips_per_face == 0 || mips_per_face > full_chain || mip_count == 0 || mip_count > mips_per_face) {
    throw dds_error{"InvalidDds", "DDS: " + std::to_string(mip_count) + " mips of " + std::to_string(mips_per_face) +
                                      " per face were requested but a " + std::to_string(info.width) + "x" +
                                      std::to_string(info.height) + " chain has " + std::to_string(full_chain) + "."};
  }
  const auto stride = info.mip_offset(mips_per_face);
  const auto length = info.mip_offset(mip_count);
  if (stride > 0 && face > std::numeric_limits<std::int64_t>::max() / stride) {
    throw dds_error{"InvalidDds", "DDS: face " + std::to_string(face) + " starts past 2^63 bytes."};
  }
  const auto face_start = static_cast<std::int64_t>(face) * stride;
  const auto available = static_cast<std::int64_t>(bytes.size()) - info.data_offset;
  if (available < 0 || face_start > available || length > available - face_start) {
    throw dds_error{"InvalidDds", "DDS: file is " + std::to_string(bytes.size()) + " bytes; " +
                                      std::to_string(mip_count) + " mips of face " + std::to_string(face) +
                                      " end at " + std::to_string(info.data_offset + face_start + length) + "."};
  }
  const auto begin = bytes.begin() + static_cast<std::ptrdiff_t>(info.data_offset + face_start);
  std::vector<std::uint8_t> blocks(begin, begin + static_cast<std::ptrdiff_t>(length));
  if (unsigned_rgtc) unsign_rgtc(blocks, info);
  return blocks;
}

}


// --- merged from dds_mips.cpp ---
namespace fo4::texture {
namespace {

enum class Route { none, bytes, block };

struct Support {
  Route route{Route::none};
  std::string reason;
};

Support route_for(const DdsInfo& info) {
  if (info.is_cube_map || info.face_count() > 1) return {Route::none, "cube maps and texture arrays are not supported"};
  if (info.depth > 1) return {Route::none, "volume textures are not supported"};
  switch (info.dxgi_format()) {
    case 28: case 29: case 87: case 88: case 91: case 93: case 49: case 61: case 65:
      return {Route::bytes, {}};
    case 71: case 72: case 77: case 78: case 80: case 83:
      return {Route::block, {}};
    default:
      return {Route::none, std::string(info.format.name) + " cannot be written in process"};
  }
}

std::vector<std::uint8_t> box_down(std::span<const std::uint8_t> src, int width, int height, int channels, int& out_width,
                                   int& out_height) {
  out_width = std::max(1, width / 2);
  out_height = std::max(1, height / 2);
  std::vector<std::uint8_t> out(static_cast<std::size_t>(out_width) * static_cast<std::size_t>(out_height) *
                                static_cast<std::size_t>(channels));
  const auto at = [&](int x, int y, int c) {
    return static_cast<int>(src[(static_cast<std::size_t>(y) * static_cast<std::size_t>(width) + static_cast<std::size_t>(x)) *
                                    static_cast<std::size_t>(channels) +
                                static_cast<std::size_t>(c)]);
  };
  std::size_t next = 0;
  for (int y = 0; y < out_height; ++y) {
    const int y0 = std::min(2 * y, height - 1);
    const int y1 = std::min(2 * y + 1, height - 1);
    for (int x = 0; x < out_width; ++x) {
      const int x0 = std::min(2 * x, width - 1);
      const int x1 = std::min(2 * x + 1, width - 1);
      for (int c = 0; c < channels; ++c) {
        out[next++] = static_cast<std::uint8_t>((at(x0, y0, c) + at(x1, y0, c) + at(x0, y1, c) + at(x1, y1, c) + 2) / 4);
      }
    }
  }
  return out;
}

std::vector<std::uint8_t> encode_level(std::uint8_t dxgi, std::span<const std::uint8_t> rgba, int width, int height) {
  switch (dxgi) {
    case 28: return {rgba.begin(), rgba.end()};
    case 71: case 72: return encode_bc1(rgba, width, height);
    case 77: case 78: return encode_bc3(rgba, width, height);
    case 80: return encode_bc4(rgba, width, height);
    default: return encode_bc5(rgba, width, height);
  }
}

bool opaque(std::span<const std::uint8_t> rgba) {
  for (std::size_t at = 3; at < rgba.size(); at += 4) {
    if (rgba[at] < 255) return false;
  }
  return true;
}

bool is_plain_2d(const DdsInfo& info) { return !info.is_cube_map && info.face_count() <= 1 && info.depth <= 1; }

}  // namespace

bool can_convert_to(std::uint8_t dxgi) noexcept {
  return dxgi == 28 || dxgi == 71 || dxgi == 72 || dxgi == 77 || dxgi == 78 || dxgi == 80 || dxgi == 83;
}

std::vector<std::uint8_t> convert_dds(std::span<const std::uint8_t> bytes, std::uint8_t target) {
  const auto info = read_dds(bytes);
  const auto format = lookup_format(target);
  if (!can_convert_to(target) || !format) {
    throw dds_error{"UnsupportedFormat", "DDS: format " + std::to_string(target) + " cannot be written in process."};
  }
  if (!is_plain_2d(info)) throw dds_error{"UnsupportedFormat", "DDS: only plain 2D textures can be converted."};
  std::uint32_t width = 0;
  std::uint32_t height = 0;
  auto rgba = decode_dds_rgba(bytes, 0, false, width, height);
  if ((target == 71 || target == 72) && !opaque(rgba)) {
    throw dds_error{"UnsupportedFormat", "DDS: BC1 cannot hold transparent texels."};
  }
  const int count = full_mip_count(info.width, info.height);
  std::vector<std::uint8_t> payload;
  int level_width = static_cast<int>(width);
  int level_height = static_cast<int>(height);
  for (int mip = 0; mip < count; ++mip) {
    if (mip > 0) {
      int next_width = 0;
      int next_height = 0;
      rgba = box_down(rgba, level_width, level_height, 4, next_width, next_height);
      level_width = next_width;
      level_height = next_height;
    }
    const auto level = encode_level(target, rgba, level_width, level_height);
    payload.insert(payload.end(), level.begin(), level.end());
  }

  DdsInfo out = info;
  out.format = *format;
  out.mip_count = count;
  out.row_pitch = 0;
  auto file = build_dds_header(out);
  file.insert(file.end(), payload.begin(), payload.end());
  return file;
}

std::uint8_t suggested_compressed_format(std::span<const std::uint8_t> bytes, std::string_view path) {
  const auto info = read_dds(bytes);
  const auto source = info.dxgi_format();
  switch (source) {
    case 28: case 29: case 87: case 88: case 91: case 93: break;
    default: return 0;
  }
  if (!is_plain_2d(info)) return 0;
  std::string lowered(path);
  std::transform(lowered.begin(), lowered.end(), lowered.begin(),
                 [](unsigned char ch) { return static_cast<char>(ch >= 'A' && ch <= 'Z' ? ch - 'A' + 'a' : ch); });
  if (lowered.ends_with("_n.dds")) return 83;
  std::uint32_t width = 0;
  std::uint32_t height = 0;
  const bool srgb = source == 29 || source == 91 || source == 93;
  if (opaque(decode_dds_rgba(bytes, 0, false, width, height))) return srgb ? 72 : 71;
  return srgb ? 78 : 77;
}

int full_mip_count(int width, int height) noexcept {
  int side = std::max({1, width, height});
  int count = 1;
  while (side > 1) {
    side /= 2;
    ++count;
  }
  return count;
}

DdsMipCheck check_dds_mips(std::span<const std::uint8_t> bytes) {
  const auto info = read_dds(bytes);
  DdsMipCheck check;
  check.format = std::string(info.format.name);
  check.width = info.width;
  check.height = info.height;
  check.mip_count = std::max(1, info.mip_count);
  check.expected_mip_count = full_mip_count(info.width, info.height);
  check.complete = check.mip_count >= check.expected_mip_count;
  const auto support = route_for(info);
  check.can_generate = support.route != Route::none;
  check.reason = support.reason;
  const auto is_pow2 = [](int value) { return value > 0 && (value & (value - 1)) == 0; };
  if (!is_pow2(info.width) || !is_pow2(info.height)) check.warnings.emplace_back("size is not a power of two");
  if (info.format.is_block_compressed() && (info.width % 4 != 0 || info.height % 4 != 0)) {
    check.warnings.emplace_back("block-compressed size is not a multiple of 4");
  }
  return check;
}

std::vector<std::uint8_t> generate_dds_mips(std::span<const std::uint8_t> bytes) {
  const auto info = read_dds(bytes);
  const auto support = route_for(info);
  if (support.route == Route::none) throw dds_error{"UnsupportedFormat", "DDS: " + support.reason + "."};

  const auto level0 = info.mip_size(0);
  const auto available = static_cast<std::int64_t>(bytes.size()) - info.data_offset;
  if (level0 <= 0 || available < level0) {
    throw dds_error{"InvalidDds", "DDS: the file holds less than its first mip level."};
  }
  const auto top = bytes.subspan(static_cast<std::size_t>(info.data_offset), static_cast<std::size_t>(level0));
  const int count = full_mip_count(info.width, info.height);

  std::vector<std::uint8_t> payload;
  int width = info.width;
  int height = info.height;
  int next_width = 0;
  int next_height = 0;
  if (support.route == Route::bytes) {
    const auto pixel = static_cast<std::size_t>(info.format.pixel_bytes);
    const auto row = static_cast<std::size_t>(width) * pixel;
    const auto pitch = static_cast<std::size_t>(info.mip_row_pitch(0));
    std::vector<std::uint8_t> level;
    level.reserve(row * static_cast<std::size_t>(height));
    for (int y = 0; y < height; ++y) {
      const auto from = top.subspan(static_cast<std::size_t>(y) * pitch, row);
      level.insert(level.end(), from.begin(), from.end());
    }
    payload = level;
    for (int mip = 1; mip < count; ++mip) {
      level = box_down(level, width, height, static_cast<int>(pixel), next_width, next_height);
      width = next_width;
      height = next_height;
      payload.insert(payload.end(), level.begin(), level.end());
    }
  } else {
    std::uint32_t decoded_width = 0;
    std::uint32_t decoded_height = 0;
    auto rgba = decode_dds_rgba(bytes, 0, false, decoded_width, decoded_height);
    if (info.dxgi_format() == 71 || info.dxgi_format() == 72) {
      for (std::size_t at = 3; at < rgba.size(); at += 4) {
        if (rgba[at] < 255) throw dds_error{"UnsupportedFormat", "DDS: a BC1 texture with transparent texels cannot be rewritten."};
      }
    }
    payload.assign(top.begin(), top.end());
    for (int mip = 1; mip < count; ++mip) {
      rgba = box_down(rgba, width, height, 4, next_width, next_height);
      width = next_width;
      height = next_height;
      const auto blocks = encode_level(info.dxgi_format(), rgba, width, height);
      payload.insert(payload.end(), blocks.begin(), blocks.end());
    }
  }

  DdsInfo out = info;
  out.mip_count = count;
  out.row_pitch = 0;
  auto file = build_dds_header(out);
  file.insert(file.end(), payload.begin(), payload.end());
  return file;
}

}  // namespace fo4::texture


// --- merged from png_encode.cpp ---
namespace fo4::texture {
namespace {

constexpr std::array<std::uint8_t, 8> k_signature{137, 80, 78, 71, 13, 10, 26, 10};
constexpr std::uint8_t k_bit_depth = 8;
constexpr std::uint8_t k_colour_type_rgba = 6;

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

}  // namespace

std::vector<std::uint8_t> encode_png_rgba(std::span<const std::uint8_t> rgba, std::uint32_t width, std::uint32_t height) {
  const std::size_t row_bytes = static_cast<std::size_t>(width) * 4;
  if (width == 0 || height == 0 || rgba.size() != row_bytes * height) {
    throw std::invalid_argument("PNG: pixel data does not match the image size");
  }

  std::vector<std::uint8_t> scanlines;
  scanlines.reserve((row_bytes + 1) * height);
  for (std::size_t y = 0; y < height; ++y) {
    scanlines.push_back(0);
    const auto row = rgba.subspan(y * row_bytes, row_bytes);
    scanlines.insert(scanlines.end(), row.begin(), row.end());
  }

  uLongf packed_size = compressBound(static_cast<uLong>(scanlines.size()));
  std::vector<std::uint8_t> packed(packed_size);
  if (compress2(packed.data(), &packed_size, scanlines.data(), static_cast<uLong>(scanlines.size()), Z_BEST_SPEED) !=
      Z_OK) {
    throw std::runtime_error("PNG: zlib could not compress the image");
  }
  packed.resize(packed_size);

  std::vector<std::uint8_t> header;
  put_u32(header, width);
  put_u32(header, height);
  header.insert(header.end(), {k_bit_depth, k_colour_type_rgba, 0, 0, 0});

  std::vector<std::uint8_t> png(k_signature.begin(), k_signature.end());
  put_chunk(png, "IHDR", header);
  put_chunk(png, "IDAT", packed);
  put_chunk(png, "IEND", {});
  return png;
}

}  // namespace fo4::texture

