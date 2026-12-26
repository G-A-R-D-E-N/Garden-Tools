#include "fo4/land/heightmap.hpp"
#include "fo4/core/error.hpp"
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <optional>
#include <span>
#include "fo4/land/layers.hpp"
#include "fo4/binary/checked.hpp"
#include <stdexcept>
#include <vector>

namespace fo4::land {

LandHeightmap decode_land_heightmap(std::span<const std::byte> vhgt) {
  if (vhgt.size() != k_vhgt_size) {
    throw parse_error(0, "vertex height map is not 1096 bytes");
  }
  LandHeightmap heightmap;
  std::memcpy(&heightmap.offset, vhgt.data(), sizeof(heightmap.offset));
  if (!std::isfinite(heightmap.offset)) {
    throw parse_error(0, "vertex height map offset is not finite");
  }
  for (std::size_t index = 0; index < k_heightmap_vertices; ++index) {
    heightmap.deltas[index] =
        static_cast<std::int8_t>(std::to_integer<std::uint8_t>(vhgt[4 + index]));
  }
  for (std::size_t index = 0; index < heightmap.trailing_bytes.size(); ++index) {
    heightmap.trailing_bytes[index] = vhgt[4 + k_heightmap_vertices + index];
  }
  return heightmap;
}

std::array<std::byte, k_vhgt_size> encode_land_heightmap(const LandHeightmap& heightmap) {
  std::array<std::byte, k_vhgt_size> out{};
  std::memcpy(out.data(), &heightmap.offset, sizeof(heightmap.offset));
  for (std::size_t index = 0; index < k_heightmap_vertices; ++index) {
    out[4 + index] = static_cast<std::byte>(static_cast<std::uint8_t>(heightmap.deltas[index]));
  }
  for (std::size_t index = 0; index < heightmap.trailing_bytes.size(); ++index) {
    out[4 + k_heightmap_vertices + index] = heightmap.trailing_bytes[index];
  }
  return out;
}

std::array<float, k_heightmap_vertices> land_heights(const LandHeightmap& heightmap) {
  std::array<float, k_heightmap_vertices> heights{};
  float row_start = heightmap.offset;
  for (std::size_t row = 0; row < k_heightmap_side; ++row) {
    float current = row_start;
    for (std::size_t column = 0; column < k_heightmap_side; ++column) {
      current += static_cast<float>(heightmap.deltas[row * k_heightmap_side + column]);
      heights[row * k_heightmap_side + column] = std::trunc(current) * k_land_height_scale;
      if (column == 0) row_start = current;
    }
  }
  return heights;
}

namespace {

std::optional<LandHeightmap> encode_from_offset(std::span<const float> heights, float offset) {
  LandHeightmap heightmap;
  heightmap.offset = offset;
  std::int64_t row_start = 0;
  for (std::size_t row = 0; row < k_heightmap_side; ++row) {
    std::int64_t previous = row_start;
    for (std::size_t column = 0; column < k_heightmap_side; ++column) {
      const auto index = row * k_heightmap_side + column;
      const double steps = std::round(static_cast<double>(heights[index]) / k_land_height_scale);
      const double units = steps - static_cast<double>(offset);
      if (std::fabs(units) > 1.0e9) return std::nullopt;
      const std::int64_t total = std::llround(steps > 0 ? std::ceil(units) : steps < 0 ? std::floor(units) : units);
      const std::int64_t delta = total - previous;
      if (delta < -128 || delta > 127) return std::nullopt;
      heightmap.deltas[index] = static_cast<std::int8_t>(delta);
      previous = total;
      if (column == 0) row_start = total;
    }
  }
  const auto decoded = land_heights(heightmap);
  for (std::size_t index = 0; index < k_heightmap_vertices; ++index) {
    if (decoded[index] != std::round(heights[index] / k_land_height_scale) * k_land_height_scale) return std::nullopt;
  }
  return heightmap;
}

}  // namespace

std::optional<LandHeightmap> make_land_heightmap(std::span<const float> heights, float offset) {
  if (heights.size() != k_heightmap_vertices) return std::nullopt;
  if (!std::isfinite(offset)) return std::nullopt;
  for (const auto height : heights) {
    if (!std::isfinite(height)) return std::nullopt;
  }
  if (auto kept = encode_from_offset(heights, offset)) return kept;
  return encode_from_offset(heights, std::round(heights[0] / k_land_height_scale));
}

std::optional<LandHeightmap> make_land_heightmap(std::span<const float> heights,
                                                 const LandHeightmap& original) {
  auto rebuilt = make_land_heightmap(heights, original.offset);
  if (rebuilt) rebuilt->trailing_bytes = original.trailing_bytes;
  return rebuilt;
}

}  // namespace fo4::land


// --- merged from layers.cpp ---
namespace fo4::land {
namespace {

using fo4::binary::checked::read_f32;
using fo4::binary::checked::read_u16;
using fo4::binary::checked::read_u32;

void append_u16(std::vector<std::byte>& out, std::uint16_t value) {
  out.push_back(static_cast<std::byte>(value & 0xFFu));
  out.push_back(static_cast<std::byte>((value >> 8u) & 0xFFu));
}

void append_u32(std::vector<std::byte>& out, std::uint32_t value) {
  append_u16(out, static_cast<std::uint16_t>(value & 0xFFFFu));
  append_u16(out, static_cast<std::uint16_t>((value >> 16u) & 0xFFFFu));
}

void append_f32(std::vector<std::byte>& out, float value) {
  std::array<std::byte, sizeof(float)> bytes{};
  std::memcpy(bytes.data(), &value, sizeof(value));
  out.insert(out.end(), bytes.begin(), bytes.end());
}

}  // namespace

LandLayerHeader parse_land_layer_header(std::span<const std::byte> payload) {
  if (payload.size() != k_layer_header_size) {
    throw parse_error(0, "land layer header is not 8 bytes");
  }
  LandLayerHeader header;
  header.texture = read_u32(payload, 0);
  header.quadrant = std::to_integer<std::uint8_t>(payload[4]);
  header.unused = std::to_integer<std::uint8_t>(payload[5]);
  header.layer = static_cast<std::int16_t>(read_u16(payload, 6));
  return header;
}

std::array<std::byte, k_layer_header_size> encode_land_layer_header(const LandLayerHeader& header) {
  std::array<std::byte, k_layer_header_size> out{};
  std::vector<std::byte> bytes;
  bytes.reserve(k_layer_header_size);
  append_u32(bytes, header.texture);
  bytes.push_back(static_cast<std::byte>(header.quadrant));
  bytes.push_back(static_cast<std::byte>(header.unused));
  append_u16(bytes, static_cast<std::uint16_t>(header.layer));
  for (std::size_t index = 0; index < k_layer_header_size; ++index) {
    out[index] = bytes[index];
  }
  return out;
}

std::vector<LandLayerVertex> parse_land_layer_vertices(std::span<const std::byte> payload) {
  if ((payload.size() % k_layer_vertex_size) != 0) {
    throw parse_error(0, "land layer vertices are not a whole number of 8-byte entries");
  }
  std::vector<LandLayerVertex> vertices;
  vertices.reserve(payload.size() / k_layer_vertex_size);
  for (std::size_t offset = 0; offset + k_layer_vertex_size <= payload.size();
       offset += k_layer_vertex_size) {
    LandLayerVertex vertex;
    vertex.position = read_u16(payload, offset);
    vertex.unused = read_u16(payload, offset + 2);
    vertex.opacity = read_f32(payload, offset + 4);
    if (!std::isfinite(vertex.opacity)) {
      throw parse_error(offset, "land layer vertex opacity is not finite");
    }
    vertices.push_back(vertex);
  }
  return vertices;
}

std::vector<std::byte> encode_land_layer_vertices(std::span<const LandLayerVertex> vertices) {
  std::vector<std::byte> out;
  out.reserve(vertices.size() * k_layer_vertex_size);
  for (const auto& vertex : vertices) {
    if (!std::isfinite(vertex.opacity)) {
      throw std::invalid_argument("land layer vertex opacity is not finite");
    }
    append_u16(out, vertex.position);
    append_u16(out, vertex.unused);
    append_f32(out, vertex.opacity);
  }
  return out;
}

std::array<LandColor, k_land_color_count> parse_land_colors(std::span<const std::byte> payload) {
  if (payload.size() != k_land_color_size) {
    throw parse_error(0, "land color payload is not 3267 bytes");
  }
  std::array<LandColor, k_land_color_count> colors{};
  for (std::size_t index = 0; index < k_land_color_count; ++index) {
    colors[index].red = std::to_integer<std::uint8_t>(payload[index * 3]);
    colors[index].green = std::to_integer<std::uint8_t>(payload[index * 3 + 1]);
    colors[index].blue = std::to_integer<std::uint8_t>(payload[index * 3 + 2]);
  }
  return colors;
}

std::array<std::byte, k_land_color_size> encode_land_colors(std::span<const LandColor> colors) {
  if (colors.size() != k_land_color_count) {
    throw std::invalid_argument("land color grid must contain exactly 1089 colors");
  }
  std::array<std::byte, k_land_color_size> out{};
  for (std::size_t index = 0; index < k_land_color_count && index < colors.size(); ++index) {
    out[index * 3] = static_cast<std::byte>(colors[index].red);
    out[index * 3 + 1] = static_cast<std::byte>(colors[index].green);
    out[index * 3 + 2] = static_cast<std::byte>(colors[index].blue);
  }
  return out;
}

}  // namespace fo4::land

