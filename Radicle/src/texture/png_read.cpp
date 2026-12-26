#include "fo4/texture/png.hpp"

#include "fo4/binary/zlib_bound.hpp"

#include <zlib.h>

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <string>
#include <utility>
#include <vector>

namespace fo4::texture {
namespace {

constexpr std::array<std::uint8_t, 8> k_png_signature{137, 80, 78, 71, 13, 10, 26, 10};

struct PngHeader {
  bool present{false};
  std::uint32_t width{0};
  std::uint32_t height{0};
  std::uint8_t depth{0};
  std::uint8_t colour{0};
  bool interlaced{false};
};

struct PngData {
  std::vector<std::uint8_t> packed;
  std::vector<std::uint8_t> palette;
  std::vector<std::uint8_t> transparency;
};

struct Pass {
  std::uint32_t x;
  std::uint32_t y;
  std::uint32_t step_x;
  std::uint32_t step_y;
};

constexpr std::array<Pass, 1> k_whole{{{0, 0, 1, 1}}};
constexpr std::array<Pass, 7> k_adam7{
    {{0, 0, 8, 8}, {4, 0, 8, 8}, {0, 4, 4, 8}, {2, 0, 4, 4}, {0, 2, 2, 4}, {1, 0, 2, 2}, {0, 1, 1, 2}}};

PngRead failure(std::string message) { return {std::nullopt, std::move(message)}; }

std::uint32_t read_be32(std::span<const std::uint8_t> bytes, std::size_t at) {
  return (std::uint32_t{bytes[at]} << 24) | (std::uint32_t{bytes[at + 1]} << 16) | (std::uint32_t{bytes[at + 2]} << 8) |
         std::uint32_t{bytes[at + 3]};
}

std::uint8_t paeth(std::uint8_t a, std::uint8_t b, std::uint8_t c) {
  const int p = int{a} + int{b} - int{c};
  const int pa = std::abs(p - int{a});
  const int pb = std::abs(p - int{b});
  const int pc = std::abs(p - int{c});
  if (pa <= pb && pa <= pc) return a;
  return pb <= pc ? b : c;
}

std::optional<std::string> read_chunks(std::span<const std::uint8_t> bytes, PngHeader& header, PngData& data) {
  std::size_t at = k_png_signature.size();
  while (at + 12 <= bytes.size()) {
    const auto length = read_be32(bytes, at);
    if (length > bytes.size() - at - 12) return "The PNG file is cut short";
    const std::string type(reinterpret_cast<const char*>(bytes.data() + at + 4), 4);
    const auto payload = bytes.subspan(at + 8, length);
    if (type == "IHDR") {
      if (length != 13) return "The PNG header is malformed";
      header.width = read_be32(payload, 0);
      header.height = read_be32(payload, 4);
      header.depth = payload[8];
      header.colour = payload[9];
      if (payload[10] != 0 || payload[11] != 0 || payload[12] > 1) {
        return "The PNG uses an unknown compression, filter or interlace method";
      }
      header.interlaced = payload[12] == 1;
      header.present = true;
    } else if (type == "PLTE") {
      if (length == 0 || length > 768 || length % 3 != 0) return "The PNG palette is malformed";
      data.palette.assign(payload.begin(), payload.end());
    } else if (type == "tRNS") {
      data.transparency.assign(payload.begin(), payload.end());
    } else if (type == "IDAT") {
      data.packed.insert(data.packed.end(), payload.begin(), payload.end());
    } else if (type == "IEND") {
      break;
    }
    at += std::size_t{length} + 12;
  }
  return std::nullopt;
}

std::optional<std::string> check_header(const PngHeader& header, std::uint64_t max_pixels, std::uint8_t& channels) {
  if (!header.present) return "The PNG has no header";
  if (header.width == 0 || header.height == 0 || std::uint64_t{header.width} * header.height > max_pixels) {
    return "The PNG size is outside the supported range";
  }
  switch (header.colour) {
    case 0: channels = 1; break;
    case 2: channels = 3; break;
    case 3: channels = 1; break;
    case 4: channels = 2; break;
    case 6: channels = 4; break;
    default: return "The PNG uses an unknown colour type";
  }
  const auto depth = header.depth;
  const bool packed = depth == 1 || depth == 2 || depth == 4;
  const bool valid = depth == 8 || (depth == 16 && header.colour != 3) ||
                     (packed && (header.colour == 0 || header.colour == 3));
  if (!valid) return "The PNG uses a bit depth its colour type does not allow";
  return std::nullopt;
}

std::optional<std::vector<std::uint8_t>> inflate_rows(const std::vector<std::uint8_t>& packed, std::size_t raw_size) {
  if (raw_size > packed.size() * binary::k_zlib_max_expansion + binary::k_zlib_slack_bytes) return std::nullopt;
  std::vector<std::uint8_t> raw(raw_size);
  uLongf inflated = static_cast<uLongf>(raw.size());
  if (uncompress(raw.data(), &inflated, packed.data(), static_cast<uLong>(packed.size())) != Z_OK ||
      inflated != raw.size()) {
    return std::nullopt;
  }
  return raw;
}

bool unfilter_row(std::uint8_t filter, const std::uint8_t* values, std::size_t row_bytes, std::size_t pixel_bytes,
                  const std::uint8_t* previous, std::uint8_t* current) {
  for (std::size_t i = 0; i < row_bytes; ++i) {
    const std::uint8_t value = values[i];
    const std::uint8_t left = i >= pixel_bytes ? current[i - pixel_bytes] : 0;
    const std::uint8_t up = previous ? previous[i] : 0;
    const std::uint8_t corner = previous && i >= pixel_bytes ? previous[i - pixel_bytes] : 0;
    switch (filter) {
      case 0: current[i] = value; break;
      case 1: current[i] = static_cast<std::uint8_t>(value + left); break;
      case 2: current[i] = static_cast<std::uint8_t>(value + up); break;
      case 3: current[i] = static_cast<std::uint8_t>(value + ((int{left} + int{up}) / 2)); break;
      case 4: current[i] = static_cast<std::uint8_t>(value + paeth(left, up, corner)); break;
      default: return false;
    }
  }
  return true;
}

std::uint32_t pass_size(std::uint32_t full, std::uint32_t first, std::uint32_t step) {
  return full > first ? (full - first + step - 1) / step : 0;
}

std::size_t pass_row_bytes(std::uint32_t width, const PngHeader& header, std::uint8_t channels) {
  return (std::size_t{width} * channels * header.depth + 7) / 8;
}

std::optional<std::string> decode_passes(const PngHeader& header, const PngData& data, std::uint8_t channels,
                                         std::vector<std::uint8_t>& samples) {
  const std::span<const Pass> passes =
      header.interlaced ? std::span<const Pass>(k_adam7) : std::span<const Pass>(k_whole);
  std::size_t raw_size = 0;
  for (const auto& pass : passes) {
    const auto width = pass_size(header.width, pass.x, pass.step_x);
    const auto height = pass_size(header.height, pass.y, pass.step_y);
    if (width != 0) raw_size += (pass_row_bytes(width, header, channels) + 1) * height;
  }
  const auto raw = inflate_rows(data.packed, raw_size);
  if (!raw) return "The PNG image data could not be decompressed";

  const std::size_t sample = header.depth == 16 ? 2 : 1;
  const std::size_t pixel = sample * channels;
  const std::size_t filter_step = std::max<std::size_t>(1, std::size_t{channels} * header.depth / 8);
  samples.assign(std::size_t{header.width} * header.height * pixel, 0);
  std::size_t at = 0;
  for (const auto& pass : passes) {
    const auto width = pass_size(header.width, pass.x, pass.step_x);
    const auto height = pass_size(header.height, pass.y, pass.step_y);
    if (width == 0) continue;
    const auto row_bytes = pass_row_bytes(width, header, channels);
    std::vector<std::uint8_t> previous(row_bytes);
    std::vector<std::uint8_t> current(row_bytes);
    for (std::uint32_t row = 0; row < height; ++row, at += row_bytes + 1) {
      const auto* line = raw->data() + at;
      if (!unfilter_row(line[0], line + 1, row_bytes, filter_step, row == 0 ? nullptr : previous.data(),
                        current.data())) {
        return "The PNG uses an unknown row filter";
      }
      const std::size_t y = pass.y + std::size_t{row} * pass.step_y;
      for (std::uint32_t column = 0; column < width; ++column) {
        const std::size_t x = pass.x + std::size_t{column} * pass.step_x;
        auto* to = samples.data() + (y * header.width + x) * pixel;
        if (header.depth >= 8) {
          std::copy_n(current.data() + std::size_t{column} * pixel, pixel, to);
        } else {
          const std::size_t bit = std::size_t{column} * header.depth;
          *to = static_cast<std::uint8_t>((current[bit / 8] >> (8 - header.depth - bit % 8)) &
                                          ((1 << header.depth) - 1));
        }
      }
      previous.swap(current);
    }
  }
  return std::nullopt;
}

std::optional<std::string> expand_palette(const PngData& data, PngImage& image) {
  const std::size_t colours = data.palette.size() / 3;
  if (colours == 0) return "The palette PNG has no palette";
  const std::size_t channels = data.transparency.empty() ? 3 : 4;
  std::vector<std::uint8_t> out(image.rows.size() * channels);
  for (std::size_t i = 0; i < image.rows.size(); ++i) {
    const std::size_t index = image.rows[i];
    if (index >= colours) return "The PNG palette index is out of range";
    std::copy_n(data.palette.data() + index * 3, 3, out.data() + i * channels);
    if (channels == 4) out[i * 4 + 3] = index < data.transparency.size() ? data.transparency[index] : 255;
  }
  image.rows = std::move(out);
  image.channels = static_cast<std::uint8_t>(channels);
  image.indexed = true;
  return std::nullopt;
}

void apply_colour_key(const std::vector<std::uint8_t>& key, std::uint8_t source_depth, PngImage& image) {
  const std::size_t sample = image.depth / 8;
  const std::size_t channels = image.channels;
  if ((channels != 1 && channels != 3) || key.size() != channels * 2) return;
  const std::size_t count = std::size_t{image.width} * image.height;
  std::vector<std::uint8_t> out(count * (channels + 1) * sample);
  for (std::size_t i = 0; i < count; ++i) {
    const auto* from = image.rows.data() + i * channels * sample;
    auto* to = out.data() + i * (channels + 1) * sample;
    bool matches = true;
    for (std::size_t c = 0; c < channels; ++c) {
      const unsigned value = source_depth == 16 ? (unsigned{from[c * 2]} << 8) | from[c * 2 + 1] : unsigned{from[c]};
      matches = matches && value == ((unsigned{key[c * 2]} << 8) | key[c * 2 + 1]);
    }
    std::copy_n(from, channels * sample, to);
    std::fill_n(to + channels * sample, sample, matches ? std::uint8_t{0} : std::uint8_t{255});
  }
  image.rows = std::move(out);
  image.channels = static_cast<std::uint8_t>(channels + 1);
}

}  // namespace

bool has_png_signature(std::span<const std::uint8_t> bytes) noexcept {
  return bytes.size() >= k_png_signature.size() &&
         std::equal(k_png_signature.begin(), k_png_signature.end(), bytes.begin());
}

PngRead read_png(std::span<const std::uint8_t> bytes, std::uint64_t max_pixels) {
  if (!has_png_signature(bytes)) return failure("The file is not a PNG image");
  PngHeader header;
  PngData data;
  if (auto error = read_chunks(bytes, header, data)) return failure(*error);
  std::uint8_t channels = 0;
  if (auto error = check_header(header, max_pixels, channels)) return failure(*error);
  PngImage image{header.width, header.height, channels,
                 static_cast<std::uint8_t>(header.depth == 16 ? 16 : 8), {}};
  if (auto error = decode_passes(header, data, channels, image.rows)) return failure(*error);
  if (header.colour == 3) {
    if (auto error = expand_palette(data, image)) return failure(*error);
  } else {
    apply_colour_key(data.transparency, header.depth, image);
    if (header.depth < 8) {
      const auto scale = 255 / ((1 << header.depth) - 1);
      for (std::size_t i = 0; i < image.rows.size(); i += image.channels) {
        image.rows[i] = static_cast<std::uint8_t>(image.rows[i] * scale);
      }
    }
  }
  return {std::move(image), {}};
}

}  // namespace fo4::texture
