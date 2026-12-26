#include "fo4/lod/object_options.hpp"

#include "fo4/core/hash.hpp"
#include "fo4/lod/lod_surface.hpp"

#include <bit>
#include <cmath>

namespace fo4::lod {
namespace {

bool power_of_two(int value) { return value > 0 && (value & (value - 1)) == 0; }

bool known_format(ObjectAtlasFormat format) { return static_cast<std::uint8_t>(format) <= 7; }

}  // namespace

std::string validate_object_options(const ObjectLodOptions& options) {
  const auto size_bad = [](int value, int low, int high) { return !power_of_two(value) || value < low || value > high; };
  if (size_bad(options.atlas_width, k_object_options_atlas_min, k_object_options_atlas_max)) {
    return "atlas width must be a power of two from 256 to 8192";
  }
  if (size_bad(options.atlas_height, k_object_options_atlas_min, k_object_options_atlas_max)) {
    return "atlas height must be a power of two from 256 to 8192";
  }
  if (size_bad(options.max_texture_size, k_object_options_texture_min, k_object_options_texture_max)) {
    return "max texture size must be a power of two from 64 to 2048";
  }
  if (!known_format(options.diffuse_format) || !known_format(options.normal_format) ||
      !known_format(options.specular_format)) {
    return "an atlas format is not one of the eight xLODGen formats";
  }
  if (options.default_alpha_threshold < 0 || options.default_alpha_threshold > 255) {
    return "default alpha threshold must be 0 to 255";
  }
  if (!std::isfinite(options.uv_range) || options.uv_range < k_object_options_uv_min ||
      options.uv_range > k_object_options_uv_max) {
    return "UV range must be 1.0 to 10.0";
  }
  if (options.brightness < -k_object_options_brightness_limit || options.brightness > k_object_options_brightness_limit) {
    return "brightness must be -30 to 30";
  }
  return {};
}

std::uint64_t object_options_digest(const ObjectLodOptions& options) {
  std::uint64_t hash = k_fnv64_offset;
  const auto mix = [&hash](std::uint64_t value) {
    for (int shift = 0; shift < 64; shift += 8) {
      hash ^= (value >> shift) & 0xFFU;
      hash *= k_fnv64_prime;
    }
  };
  mix(1);
  mix(static_cast<std::uint64_t>(options.atlas_width));
  mix(static_cast<std::uint64_t>(options.atlas_height));
  mix(static_cast<std::uint64_t>(options.max_texture_size));
  mix(static_cast<std::uint64_t>(options.diffuse_format));
  mix(static_cast<std::uint64_t>(options.normal_format));
  mix(static_cast<std::uint64_t>(options.specular_format));
  mix(static_cast<std::uint64_t>(options.default_alpha_threshold));
  mix(options.use_source_alpha_threshold ? 1 : 0);
  mix(options.no_tangents ? 1 : 0);
  mix(options.no_vertex_colors ? 1 : 0);
  mix(options.use_backlight_power ? 1 : 0);
  mix(std::bit_cast<std::uint32_t>(options.uv_range));
  mix(static_cast<std::uint64_t>(static_cast<std::int64_t>(options.brightness)));
  return hash;
}

LodInput object_options_input(const ObjectLodOptions& options) {
  return LodInput{"lod-object-options", 0, object_options_digest(options), 0};
}

}  // namespace fo4::lod
