#pragma once

#include <cstdint>
#include <string>

namespace fo4::lod {

// Invariant: the values are the xLODGen compression list in its order, and the numbers are stored in the C ABI.
enum class ObjectAtlasFormat : std::uint8_t {
  rgb888 = 0,
  argb8888 = 1,
  rgb565 = 2,
  dxt1 = 3,
  dxt3 = 4,
  dxt5 = 5,
  bc4 = 6,
  bc5 = 7,
};

inline constexpr int k_object_options_atlas_min = 256;
inline constexpr int k_object_options_atlas_max = 8192;
inline constexpr int k_object_options_texture_min = 64;
inline constexpr int k_object_options_texture_max = 2048;
inline constexpr float k_object_options_uv_min = 1.0f;
inline constexpr float k_object_options_uv_max = 10.0f;
inline constexpr int k_object_options_brightness_limit = 30;

// Invariant: the defaults are xLODGen's FO4 defaults, so a caller that sets nothing gets xLODGen's output choices.
struct ObjectLodOptions {
  int atlas_width{4096};
  int atlas_height{4096};
  int max_texture_size{512};
  ObjectAtlasFormat diffuse_format{ObjectAtlasFormat::dxt5};
  ObjectAtlasFormat normal_format{ObjectAtlasFormat::bc5};
  ObjectAtlasFormat specular_format{ObjectAtlasFormat::bc5};
  int default_alpha_threshold{128};
  bool use_source_alpha_threshold{false};
  bool no_tangents{false};
  bool no_vertex_colors{false};
  bool use_backlight_power{false};
  float uv_range{1.1f};
  int brightness{0};

  friend bool operator==(const ObjectLodOptions&, const ObjectLodOptions&) = default;
};

// Invariant: empty means valid; otherwise the text names the first field that is out of range.
std::string validate_object_options(const ObjectLodOptions& options);

// Invariant: fields are hashed one by one in a fixed order, never as raw struct bytes, so padding cannot change it.
std::uint64_t object_options_digest(const ObjectLodOptions& options);

}  // namespace fo4::lod
