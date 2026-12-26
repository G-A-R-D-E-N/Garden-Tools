#include "swf_internal.hpp"

#include <zlib.h>

#include <cstddef>
#include <cstdint>
#include <span>
#include <utility>
#include <vector>
#include "fo4/swf/swf_text_edit.hpp"
#include "../binary/zlib_deflate.hpp"
#include "fo4/swf/swf_display.hpp"
#include <algorithm>
#include <cmath>
#include <iterator>
#include <optional>
#include <string_view>
#include <string>

// --- Merged from swf_bitmap.cpp ---
namespace fo4::swf::detail {

namespace {

constexpr std::size_t kMaxAlphaBytes = 64u * 1024u * 1024u;

struct JpegSize {
  std::uint16_t width{0};
  std::uint16_t height{0};
  bool known{false};
};

JpegSize scan_jpeg_size(std::span<const std::byte> data) {
  JpegSize size;
  std::size_t position = 0;
  if (data.size() < 4 || byte_at(data, 0) != 0xFF || byte_at(data, 1) != 0xD8) {
    return size;
  }
  position = 2;
  while (position + 1 < data.size()) {
    if (byte_at(data, position) != 0xFF) {
      return size;
    }
    auto marker_position = position + 1;
    while (marker_position < data.size() && byte_at(data, marker_position) == 0xFF) {
      ++marker_position;
    }
    if (marker_position >= data.size()) {
      return size;
    }
    const auto marker = byte_at(data, marker_position);
    position = marker_position + 1;
    if (marker == 0xD9 || marker == 0xDA) {
      return size;
    }
    if (marker == 0x01 || (marker >= 0xD0 && marker <= 0xD7)) {
      continue;
    }
    if (position + 1 >= data.size()) {
      return size;
    }
    const auto length = static_cast<std::size_t>(
        static_cast<std::uint16_t>(byte_at(data, position) << 8) | byte_at(data, position + 1));
    if (length < 2 || position + length > data.size()) {
      return size;
    }
    const bool is_sof = (marker >= 0xC0 && marker <= 0xCF) && marker != 0xC4 && marker != 0xC8 &&
                        marker != 0xCC;
    if (is_sof) {
      if (length < 7) {
        return size;
      }
      size.height = static_cast<std::uint16_t>((byte_at(data, position + 3) << 8) |
                                               byte_at(data, position + 4));
      size.width = static_cast<std::uint16_t>((byte_at(data, position + 5) << 8) |
                                              byte_at(data, position + 6));
      size.known = size.width != 0 && size.height != 0;
      return size;
    }
    position += length;
  }
  return size;
}

bool inflate_fully(std::span<const std::byte> input, std::size_t limit, std::size_t& produced) {
  if (input.empty()) {
    return false;
  }
  z_stream stream{};
  if (inflateInit(&stream) != Z_OK) {
    return false;
  }
  stream.next_in = reinterpret_cast<Bytef*>(const_cast<std::byte*>(input.data()));
  stream.avail_in = static_cast<uInt>(input.size());
  std::vector<std::byte> buffer(64u * 1024u);
  std::size_t total = 0;
  bool ok = false;
  for (;;) {
    stream.next_out = reinterpret_cast<Bytef*>(buffer.data());
    stream.avail_out = static_cast<uInt>(buffer.size());
    const auto code = inflate(&stream, Z_NO_FLUSH);
    if (code == Z_STREAM_END) {
      total += buffer.size() - stream.avail_out;
      ok = true;
      break;
    }
    if (code != Z_OK) {
      break;
    }
    total += buffer.size() - stream.avail_out;
    if (total > limit) {
      break;
    }
  }
  inflateEnd(&stream);
  produced = total;
  return ok;
}

bool inflate_alpha(std::span<const std::byte> input, JpegSize size) {
  std::size_t produced = 0;
  if (!inflate_fully(input, kMaxAlphaBytes, produced)) {
    return false;
  }
  if (!size.known) {
    return true;
  }
  return produced == static_cast<std::size_t>(size.width) * static_cast<std::size_t>(size.height);
}

}  // namespace

bool inflate_to(std::span<const std::byte> input, std::size_t expected,
                std::vector<std::byte>& unpacked) {
  if (expected > kMaxBitmapBytes) {
    return false;
  }
  unpacked.assign(expected == 0 ? 1 : expected, std::byte{0});
  uLongf length = static_cast<uLongf>(unpacked.size());
  const auto code = uncompress(reinterpret_cast<Bytef*>(unpacked.data()), &length,
                               reinterpret_cast<const Bytef*>(input.data()),
                               static_cast<uLong>(input.size()));
  return code == Z_OK && static_cast<std::size_t>(length) == expected;
}

SwfStatus decode_bitmap_tag(std::span<const std::byte> data, SwfTag& out_tag) {
  Cursor cursor{data, 0};
  SwfBitmap bitmap;
  if (!cursor.u16(bitmap.character_id) || !cursor.u8(bitmap.format) || !cursor.u16(bitmap.width) ||
      !cursor.u16(bitmap.height)) {
    return SwfStatus::malformed_tag;
  }
  if (bitmap.width == 0 || bitmap.height == 0) {
    return SwfStatus::malformed_tag;
  }
  std::size_t palette = 0;
  switch (bitmap.format) {
    case 3: {
      std::uint8_t table_size = 0;
      if (!cursor.u8(table_size)) {
        return SwfStatus::malformed_tag;
      }
      bitmap.color_table_size = table_size;
      palette = static_cast<std::size_t>(table_size + 1u) * (out_tag.code == tag::kDefineBitsLossless2 ? 4u : 3u);
      break;
    }
    case 4:
      palette = 0;
      break;
    case 5:
      palette = 0;
      break;
    default:
      return SwfStatus::malformed_tag;
  }
  const auto pixels = static_cast<std::size_t>(bitmap.format == 3 ? 1u : (bitmap.format == 4 ? 2u : 4u));
  const auto row = (static_cast<std::size_t>(bitmap.width) * pixels + 3u) & ~std::size_t{3};
  if (row > kMaxBitmapBytes / static_cast<std::size_t>(bitmap.height)) {
    return SwfStatus::malformed_tag;
  }
  const auto expected = row * static_cast<std::size_t>(bitmap.height) + palette;
  if (expected > kMaxBitmapBytes) {
    return SwfStatus::malformed_tag;
  }
  const auto packed = data.subspan(cursor.position);
  std::vector<std::byte> unpacked;
  if (packed.empty() || !inflate_to(packed, expected, unpacked)) {
    return SwfStatus::malformed_tag;
  }
  bitmap.packed.assign(packed.begin(), packed.end());
  bitmap.data_size = packed.size();
  bitmap.has_alpha = out_tag.code == tag::kDefineBitsLossless2;
  out_tag.bitmap = std::move(bitmap);
  return SwfStatus::ok;
}

SwfStatus decode_jpeg_tag(std::span<const std::byte> data, SwfTag& out_tag) {
  if (out_tag.code == tag::kJpegTables) {
    SwfJpegTables tables;
    tables.size = data.size();
    out_tag.jpeg_tables = tables;
    return SwfStatus::ok;
  }
  Cursor cursor{data, 0};
  SwfJpeg jpeg;
  if (!cursor.u16(jpeg.character_id)) {
    return SwfStatus::malformed_tag;
  }
  if (out_tag.code == tag::kDefineBits || out_tag.code == tag::kDefineBitsJpeg2) {
    jpeg.image_size = data.size() - cursor.position;
    if (jpeg.image_size == 0) {
      return SwfStatus::malformed_tag;
    }
    out_tag.jpeg = jpeg;
    return SwfStatus::ok;
  }
  std::uint32_t image_size = 0;
  if (!cursor.u32(image_size)) {
    return SwfStatus::malformed_tag;
  }
  if (out_tag.code == tag::kDefineBitsJpeg4 && !cursor.u16(jpeg.deblock)) {
    return SwfStatus::malformed_tag;
  }
  if (cursor.position > data.size() || data.size() - cursor.position < image_size) {
    return SwfStatus::malformed_tag;
  }
  const auto image = data.subspan(cursor.position, image_size);
  cursor.position += image_size;
  const auto alpha = data.subspan(cursor.position);
  jpeg.image_size = image_size;
  jpeg.has_alpha = !alpha.empty();
  jpeg.alpha_size = alpha.size();
  if (jpeg.has_alpha && !inflate_alpha(alpha, scan_jpeg_size(image))) {
    return SwfStatus::malformed_tag;
  }
  out_tag.jpeg = jpeg;
  return SwfStatus::ok;
}

}  // namespace fo4::swf::detail

// --- Merged from swf_bitmap_png.cpp ---
namespace fo4::swf {

namespace {

constexpr std::uint8_t kSignature[] = {137, 80, 78, 71, 13, 10, 26, 10};

constexpr std::uint8_t kOpaque = 255;

void append_u32(std::vector<std::uint8_t>& out, std::uint32_t value) {
  out.push_back(static_cast<std::uint8_t>(value >> 24));
  out.push_back(static_cast<std::uint8_t>(value >> 16));
  out.push_back(static_cast<std::uint8_t>(value >> 8));
  out.push_back(static_cast<std::uint8_t>(value));
}

void append_chunk(std::vector<std::uint8_t>& out, std::string_view type,
                  std::span<const std::uint8_t> payload) {
  auto crc = crc32(0L, reinterpret_cast<const Bytef*>(type.data()), static_cast<uInt>(type.size()));
  // Must skip an empty payload: crc32(crc, NULL, 0) returns 0, dropping the type bytes.
  if (!payload.empty()) {
    crc = crc32(crc, payload.data(), static_cast<uInt>(payload.size()));
  }
  append_u32(out, static_cast<std::uint32_t>(payload.size()));
  out.insert(out.end(), type.begin(), type.end());
  out.insert(out.end(), payload.begin(), payload.end());
  append_u32(out, static_cast<std::uint32_t>(crc));
}

std::uint8_t straight(std::uint8_t channel, std::uint8_t alpha) {
  if (alpha == 0) {
    return channel;
  }
  return static_cast<std::uint8_t>(std::min(255.0, std::nearbyint(channel * 255.0 / alpha)));
}

void put_pixel(std::uint8_t* out, std::uint8_t red, std::uint8_t green, std::uint8_t blue,
               std::uint8_t alpha) {
  out[0] = straight(red, alpha);
  out[1] = straight(green, alpha);
  out[2] = straight(blue, alpha);
  out[3] = alpha;
}

}  // namespace

std::optional<std::vector<std::uint8_t>> bitmap_to_png(const SwfBitmap& bitmap) {
  if (bitmap.format != 3 && bitmap.format != 5) {
    return std::nullopt;
  }
  const std::size_t width = bitmap.width;
  const std::size_t height = bitmap.height;
  if (width == 0 || height == 0) {
    return std::nullopt;
  }
  const std::size_t entry_bytes = bitmap.has_alpha ? 4 : 3;
  const std::size_t pixel_bytes = bitmap.format == 3 ? 1 : 4;
  const std::size_t row = (width * pixel_bytes + 3) & ~std::size_t{3};
  std::size_t palette_entries = 0;
  if (bitmap.format == 3) {
    if (!bitmap.color_table_size) {
      return std::nullopt;
    }
    palette_entries = *bitmap.color_table_size + 1u;
  }
  const std::size_t palette_bytes = palette_entries * entry_bytes;
  std::vector<std::byte> pixels;
  if (!detail::inflate_to(bitmap.packed, palette_bytes + row * height, pixels)) {
    return std::nullopt;
  }
  const auto at = [&pixels](std::size_t offset) {
    return std::to_integer<std::uint8_t>(pixels[offset]);
  };

  const std::size_t stride = 1 + width * 4;
  std::vector<std::uint8_t> scanlines(stride * height, 0);
  for (std::size_t y = 0; y < height; ++y) {
    const std::size_t source = palette_bytes + y * row;
    std::uint8_t* out = scanlines.data() + y * stride + 1;
    for (std::size_t x = 0; x < width; ++x) {
      std::uint8_t* pixel = out + x * 4;
      if (bitmap.format == 3) {
        const std::size_t index = at(source + x);
        if (index >= palette_entries) {
          return std::nullopt;
        }
        const std::size_t entry = index * entry_bytes;
        put_pixel(pixel, at(entry), at(entry + 1), at(entry + 2),
                  bitmap.has_alpha ? at(entry + 3) : kOpaque);
      } else {
        const std::size_t argb = source + x * 4;
        put_pixel(pixel, at(argb + 1), at(argb + 2), at(argb + 3),
                  bitmap.has_alpha ? at(argb) : kOpaque);
      }
    }
  }

  std::vector<std::uint8_t> header;
  append_u32(header, static_cast<std::uint32_t>(width));
  append_u32(header, static_cast<std::uint32_t>(height));
  header.insert(header.end(), {8, 6, 0, 0, 0});

  uLongf packed_size = compressBound(static_cast<uLong>(scanlines.size()));
  std::vector<std::uint8_t> packed(packed_size);
  if (compress2(packed.data(), &packed_size, scanlines.data(),
                static_cast<uLong>(scanlines.size()), Z_BEST_COMPRESSION) != Z_OK) {
    return std::nullopt;
  }
  packed.resize(packed_size);

  std::vector<std::uint8_t> png(std::begin(kSignature), std::end(kSignature));
  append_chunk(png, "IHDR", header);
  append_chunk(png, "IDAT", packed);
  append_chunk(png, "IEND", {});
  return png;
}

}  // namespace fo4::swf

// --- Merged from swf_bitmap_edit.cpp ---
namespace fo4::swf {

namespace {

constexpr std::uint8_t kFormatTrueColour = 5;

constexpr std::size_t kBytesPerPixel = 4;

std::uint8_t premultiply(std::uint8_t channel, std::uint8_t alpha) {
  return static_cast<std::uint8_t>(std::nearbyint(channel * static_cast<double>(alpha) / 255.0));
}

void append_u16(std::vector<std::byte>& out, std::uint16_t value) {
  out.push_back(static_cast<std::byte>(value & 0xFFu));
  out.push_back(static_cast<std::byte>(value >> 8));
}

std::vector<std::byte> argb_bytes(std::span<const std::uint8_t> rgba, bool has_alpha) {
  std::vector<std::byte> raw;
  raw.reserve(rgba.size());
  for (std::size_t at = 0; at < rgba.size(); at += kBytesPerPixel) {
    const std::uint8_t alpha = rgba[at + 3];
    raw.push_back(static_cast<std::byte>(has_alpha ? alpha : 0));
    for (std::size_t channel = 0; channel < 3; ++channel) {
      const std::uint8_t value =
          has_alpha ? premultiply(rgba[at + channel], alpha) : rgba[at + channel];
      raw.push_back(static_cast<std::byte>(value));
    }
  }
  return raw;
}

}  // namespace

SwfBitmapEditStatus replace_bitmap_lossless(SwfFile& file, std::uint16_t character_id,
                                            std::uint16_t width, std::uint16_t height,
                                            std::span<const std::uint8_t> rgba, bool has_alpha) {
  SwfCharacterModel model;
  std::string message;
  if (!build_character_model(file, model, message)) {
    return SwfBitmapEditStatus::malformed_file;
  }
  const SwfCharacter* character = find_character(model, character_id);
  if (character == nullptr) {
    return SwfBitmapEditStatus::unknown_character;
  }
  const auto code = file.tags[character->tag_index].code;
  if (code != tag::kDefineBitsLossless && code != tag::kDefineBitsLossless2) {
    return SwfBitmapEditStatus::not_a_lossless_bitmap;
  }
  if (width == 0 || height == 0 ||
      static_cast<std::size_t>(height) >
          detail::kMaxBitmapBytes / (static_cast<std::size_t>(width) * kBytesPerPixel)) {
    return SwfBitmapEditStatus::bad_dimensions;
  }
  const std::size_t pixel_bytes = static_cast<std::size_t>(width) * height * kBytesPerPixel;
  if (rgba.size() != pixel_bytes) {
    return SwfBitmapEditStatus::pixel_size_mismatch;
  }
  std::vector<std::byte> packed;
  if (!binary::zlib_deflate(argb_bytes(rgba, has_alpha), Z_BEST_COMPRESSION, packed)) {
    return SwfBitmapEditStatus::encode_failed;
  }

  SwfTag replacement;
  replacement.code = has_alpha ? tag::kDefineBitsLossless2 : tag::kDefineBitsLossless;
  append_u16(replacement.payload, character_id);
  replacement.payload.push_back(static_cast<std::byte>(kFormatTrueColour));
  append_u16(replacement.payload, width);
  append_u16(replacement.payload, height);
  replacement.payload.insert(replacement.payload.end(), packed.begin(), packed.end());

  SwfTagPlan plan;
  plan.removals.push_back(SwfTagRemoval{character->tag_index});
  plan.insertions.push_back(SwfTagInsertion{character->tag_index, std::move(replacement)});
  SwfTagPlanResult applied;
  if (!apply_tag_plan(file, plan, applied)) {
    return SwfBitmapEditStatus::encode_failed;
  }
  return SwfBitmapEditStatus::ok;
}

}  // namespace fo4::swf
