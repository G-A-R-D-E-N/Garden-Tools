#include "fo4/texture/dds_mips.hpp"

#include "fo4/texture/dds.hpp"

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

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
