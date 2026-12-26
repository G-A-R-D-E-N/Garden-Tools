#include "fo4/hkx/animation.hpp"

#include "spline_eval.hpp"
#include "../write_internal.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <limits>
#include <optional>
#include <utility>
#include <vector>

namespace fo4::hkx {
namespace {

constexpr std::size_t kFramesPerBlock = 256;
constexpr std::size_t kStride = kFramesPerBlock - 1;
constexpr std::size_t kMaxSamples = 1u << 20;
constexpr std::uint8_t kPositionQuantisation = 1;
constexpr std::uint8_t kScaleQuantisation = 1;
constexpr std::uint8_t kRotationFormat = 5;
constexpr std::uint8_t kStaticRotationFlag = 1;
constexpr std::uint8_t kSplineRotationFlag = 1 << 4;
constexpr std::uint8_t kDegree = 1;

enum class Kind : std::uint8_t { identity, constant, spline };

using detail::align_up;
using detail::normalised_quaternion;

void add_bytes(std::vector<std::byte>& out, const void* data, std::size_t size) {
  const auto at = out.size();
  out.resize(at + size);
  std::memcpy(out.data() + at, data, size);
}

void add_float(std::vector<std::byte>& out, float value) { add_bytes(out, &value, sizeof value); }

void add_u16(std::vector<std::byte>& out, std::uint16_t value) { add_bytes(out, &value, sizeof value); }

void add_byte(std::vector<std::byte>& out, std::uint8_t value) { out.push_back(static_cast<std::byte>(value)); }

void pad4(std::vector<std::byte>& out) { out.resize(align_up(out.size(), 4), std::byte{0}); }

std::uint16_t quantise16(float value, float min, float max) {
  const double span = static_cast<double>(max) - static_cast<double>(min);
  if (!(span > 0.0)) return 0;
  const double scaled = (static_cast<double>(value) - static_cast<double>(min)) / span * 65535.0;
  if (!(scaled >= 0.0)) return 0;
  if (scaled >= 65535.0f) return 65535;
  return static_cast<std::uint16_t>(std::lround(scaled));
}

bool is_identity_rotation(const std::array<float, 4>& quat, float tolerance) {
  return std::fabs(quat[0]) <= tolerance && std::fabs(quat[1]) <= tolerance && std::fabs(quat[2]) <= tolerance &&
         std::fabs(std::fabs(quat[3]) - 1.0f) <= tolerance;
}

void write_knots(std::vector<std::byte>& out, std::size_t points) {
  const auto items = static_cast<std::uint16_t>(points - 1);
  add_bytes(out, &items, sizeof items);
  add_byte(out, kDegree);
  for (std::size_t at = 0; at < points + 2; ++at) {
    add_byte(out, static_cast<std::uint8_t>(at == 0 ? 0 : std::min(at - 1, points - 1)));
  }
}

std::array<Kind, 3> classify_axes(const std::array<std::vector<float>, 3>& axes,
                                  const std::array<float, 3>& neutral, float static_tolerance,
                                  std::array<float, 3>& low, std::array<float, 3>& high,
                                  std::array<float, 3>& constant) {
  std::array<Kind, 3> kinds{};
  for (std::size_t axis = 0; axis < 3; ++axis) {
    low[axis] = *std::min_element(axes[axis].begin(), axes[axis].end());
    high[axis] = *std::max_element(axes[axis].begin(), axes[axis].end());
    constant[axis] = static_cast<float>(0.5 * (static_cast<double>(low[axis]) + static_cast<double>(high[axis])));
    if (static_cast<double>(high[axis]) - static_cast<double>(low[axis]) > static_tolerance) {
      kinds[axis] = Kind::spline;
    } else if (std::fabs(low[axis] - neutral[axis]) <= static_tolerance &&
               std::fabs(high[axis] - neutral[axis]) <= static_tolerance) {
      kinds[axis] = Kind::identity;
    } else {
      kinds[axis] = Kind::constant;
    }
  }
  return kinds;
}

bool reconstructs(float low, float high) {
  const double range = static_cast<double>(high) - static_cast<double>(low);
  if (!(range <= static_cast<double>(std::numeric_limits<float>::max()))) return false;
  const auto span = static_cast<float>(range);
  return std::isfinite(low + span * 0.0f) && std::isfinite(low + span * 1.0f);
}

std::optional<std::uint8_t> write_vector(std::vector<std::byte>& out, const std::array<std::vector<float>, 3>& axes,
                                         const std::array<float, 3>& neutral, float static_tolerance) {
  std::array<float, 3> low{};
  std::array<float, 3> high{};
  std::array<float, 3> constant{};
  const auto kinds = classify_axes(axes, neutral, static_tolerance, low, high, constant);
  for (std::size_t axis = 0; axis < 3; ++axis) {
    if (kinds[axis] == Kind::spline && !reconstructs(low[axis], high[axis])) return std::nullopt;
  }
  const bool any_spline = kinds[0] == Kind::spline || kinds[1] == Kind::spline || kinds[2] == Kind::spline;

  std::uint8_t flags = 0;
  for (std::size_t axis = 0; axis < 3; ++axis) {
    if (kinds[axis] == Kind::constant) flags |= static_cast<std::uint8_t>(1U << axis);
    if (kinds[axis] == Kind::spline) flags |= static_cast<std::uint8_t>(1U << (axis + 4));
  }

  if (!any_spline) {
    for (std::size_t axis = 0; axis < 3; ++axis) {
      if (kinds[axis] == Kind::constant) add_float(out, constant[axis]);
    }
    pad4(out);
    return flags;
  }

  write_knots(out, axes[0].size());
  pad4(out);
  for (std::size_t axis = 0; axis < 3; ++axis) {
    if (kinds[axis] == Kind::spline) {
      add_float(out, low[axis]);
      add_float(out, high[axis]);
    } else if (kinds[axis] == Kind::constant) {
      add_float(out, constant[axis]);
    }
  }
  pad4(out);
  for (std::size_t point = 0; point < axes[0].size(); ++point) {
    for (std::size_t axis = 0; axis < 3; ++axis) {
      if (kinds[axis] != Kind::spline) continue;
      add_u16(out, quantise16(axes[axis][point], low[axis], high[axis]));
    }
  }
  pad4(out);
  return flags;
}

std::uint8_t write_rotation(std::vector<std::array<float, 4>>& quats, std::vector<std::byte>& out,
                            float static_tolerance) {
  for (std::size_t at = 1; at < quats.size(); ++at) {
    const auto& previous = quats[at - 1];
    const float dot = quats[at][0] * previous[0] + quats[at][1] * previous[1] + quats[at][2] * previous[2] +
                      quats[at][3] * previous[3];
    if (dot < 0.0f) {
      for (float& value : quats[at]) value = -value;
    }
  }

  bool identity = true;
  for (const auto& quat : quats) {
    if (!is_identity_rotation(quat, static_tolerance)) {
      identity = false;
      break;
    }
  }
  if (identity) return 0;

  bool constant = true;
  for (std::size_t at = 1; at < quats.size() && constant; ++at) {
    for (std::size_t component = 0; component < 4; ++component) {
      if (std::fabs(quats[at][component] - quats[0][component]) > static_tolerance) {
        constant = false;
        break;
      }
    }
  }
  if (constant) {
    pad4(out);
    for (const float value : quats[0]) add_float(out, value);
    pad4(out);
    return kStaticRotationFlag;
  }

  write_knots(out, quats.size());
  pad4(out);
  for (const auto& quat : quats) {
    for (const float value : quat) add_float(out, value);
  }
  pad4(out);
  return kSplineRotationFlag;
}

std::vector<float> axis_samples(const std::vector<std::array<float, 3>>& samples, std::size_t axis) {
  std::vector<float> values;
  values.reserve(samples.size());
  for (const auto& sample : samples) values.push_back(sample[axis]);
  return values;
}

bool positive_finite(float value) { return std::isfinite(value) && value > 0.0f; }

std::optional<std::uint8_t> write_float_channel(std::vector<std::byte>& out, const std::vector<float>& values,
                                                float static_tolerance) {
  const float low = *std::min_element(values.begin(), values.end());
  const float high = *std::max_element(values.begin(), values.end());
  const float constant = static_cast<float>(0.5 * (static_cast<double>(low) + static_cast<double>(high)));
  if (static_cast<double>(high) - static_cast<double>(low) > static_tolerance) {
    if (!reconstructs(low, high)) return std::nullopt;
    write_knots(out, values.size());
    pad4(out);
    add_float(out, low);
    add_float(out, high);
    pad4(out);
    for (const float value : values) add_u16(out, quantise16(value, low, high));
    pad4(out);
    // Invariant: bit 4 selects Spline for axis 0 and bits [2:1] = 1 select 16-bit quantisation in decode_spline_animation.
    return static_cast<std::uint8_t>((1U << 4) | (kPositionQuantisation << 1));
  }
  if (std::fabs(low) <= static_tolerance && std::fabs(high) <= static_tolerance) {
    return static_cast<std::uint8_t>(0);
  }
  add_float(out, constant);
  pad4(out);
  return static_cast<std::uint8_t>(1U);
}

bool finite_samples(const HkxInterleavedAnimation& animation) {
  for (const auto& sample : animation.translations) {
    for (const float value : sample) {
      if (!std::isfinite(value)) return false;
    }
  }
  for (const auto& sample : animation.rotations) {
    for (const float value : sample) {
      if (!std::isfinite(value)) return false;
    }
  }
  for (const auto& sample : animation.scales) {
    for (const float value : sample) {
      if (!std::isfinite(value)) return false;
    }
  }
  for (const float value : animation.float_tracks) {
    if (!std::isfinite(value)) return false;
  }
  return true;
}

bool non_negative_finite(float value) { return std::isfinite(value) && value >= 0.0f; }

bool valid_spline_options(const HkxSplineOptions& options) {
  return non_negative_finite(options.position_tolerance) && non_negative_finite(options.rotation_tolerance) &&
         non_negative_finite(options.scale_tolerance) && non_negative_finite(options.static_tolerance);
}

bool valid_spline_inputs(const HkxInterleavedAnimation& animation, const HkxSplineOptions& options) {
  if (!positive_finite(animation.duration) || !valid_spline_options(options)) return false;
  if (animation.frame_count == 0 || animation.track_count == 0) return false;
  const auto min_frames = std::max<std::size_t>(animation.frame_count, 2);
  if (min_frames > kMaxSamples / animation.track_count) return false;
  const auto given = animation.frame_count * animation.track_count;
  if (animation.translations.size() != given || animation.rotations.size() != given ||
      animation.scales.size() != given) {
    return false;
  }
  if (animation.float_track_count == 0) return animation.float_tracks.empty();
  return min_frames <= kMaxSamples / animation.float_track_count &&
         animation.float_tracks.size() == animation.frame_count * animation.float_track_count;
}

HkxInterleavedAnimation duplicate_single_frame(const HkxInterleavedAnimation& animation) {
  HkxInterleavedAnimation source = animation;
  if (source.frame_count != 1) return source;
  const auto tracks = source.track_count;
  source.translations.resize(tracks * 2);
  source.rotations.resize(tracks * 2);
  source.scales.resize(tracks * 2);
  for (std::size_t track = 0; track < tracks; ++track) {
    source.translations[tracks + track] = source.translations[track];
    source.rotations[tracks + track] = source.rotations[track];
    source.scales[tracks + track] = source.scales[track];
  }
  if (source.float_track_count > 0) {
    const auto ftracks = source.float_track_count;
    source.float_tracks.resize(ftracks * 2);
    for (std::size_t ft = 0; ft < ftracks; ++ft) {
      source.float_tracks[ftracks + ft] = source.float_tracks[ft];
    }
  }
  source.frame_count = 2;
  return source;
}

HkxStatus encode_transform_track(const HkxInterleavedAnimation& source, std::size_t first, std::size_t in_block,
                                 std::size_t track, float static_tolerance, std::vector<std::byte>& channels,
                                 std::byte* mask_out) {
  std::vector<std::array<float, 3>> translations;
  std::vector<std::array<float, 4>> rotations;
  std::vector<std::array<float, 3>> scales;
  translations.reserve(in_block);
  rotations.reserve(in_block);
  scales.reserve(in_block);
  for (std::size_t sample = 0; sample < in_block; ++sample) {
    const auto index = (first + sample) * source.track_count + track;
    translations.push_back(source.translations[index]);
    const auto rotation = normalised_quaternion(source.rotations[index]);
    if (!rotation) return HkxStatus::BadSection;
    rotations.push_back(*rotation);
    scales.push_back(source.scales[index]);
  }

  std::array<std::vector<float>, 3> axes{};
  for (std::size_t axis = 0; axis < 3; ++axis) axes[axis] = axis_samples(translations, axis);
  const auto position_flags = write_vector(channels, axes, {0.0f, 0.0f, 0.0f}, static_tolerance);
  if (!position_flags) return HkxStatus::BadSection;
  const auto rotation_flags = write_rotation(rotations, channels, static_tolerance);
  for (std::size_t axis = 0; axis < 3; ++axis) axes[axis] = axis_samples(scales, axis);
  const auto scale_flags = write_vector(channels, axes, {1.0f, 1.0f, 1.0f}, static_tolerance);
  if (!scale_flags) return HkxStatus::BadSection;

  const auto quant = static_cast<std::uint8_t>(static_cast<std::uint8_t>(kPositionQuantisation) |
                                               static_cast<std::uint8_t>((kRotationFormat & 0x0FU) << 2) |
                                               static_cast<std::uint8_t>(kScaleQuantisation << 6));
  mask_out[0] = static_cast<std::byte>(quant);
  mask_out[1] = static_cast<std::byte>(*position_flags);
  mask_out[2] = static_cast<std::byte>(rotation_flags);
  mask_out[3] = static_cast<std::byte>(*scale_flags);
  return HkxStatus::Ok;
}

HkxStatus encode_float_tracks_block(const HkxInterleavedAnimation& source, std::size_t first, std::size_t in_block,
                                    float static_tolerance, std::vector<std::byte>& masks,
                                    std::vector<std::byte>& float_channels) {
  for (std::size_t ft = 0; ft < source.float_track_count; ++ft) {
    std::vector<float> values;
    values.reserve(in_block);
    for (std::size_t sample = 0; sample < in_block; ++sample) {
      values.push_back(source.float_tracks[(first + sample) * source.float_track_count + ft]);
    }
    const auto float_mask = write_float_channel(float_channels, values, static_tolerance);
    if (!float_mask) return HkxStatus::BadSection;
    masks[source.track_count * 4 + ft] = static_cast<std::byte>(*float_mask);
  }
  // Constraint: decode_spline_animation requires float_start < block_end - block_offset when float_tracks > 0.
  if (float_channels.empty()) float_channels.resize(4, std::byte{0});
  return HkxStatus::Ok;
}

HkxStatus encode_spline_block(const HkxInterleavedAnimation& source, const HkxSplineOptions& options,
                              std::size_t block, HkxSplineBlob& blob) {
  blob.data.resize(align_up(blob.data.size(), 16), std::byte{0});
  blob.block_offsets[block] = static_cast<std::uint32_t>(blob.data.size());
  const std::size_t first = block * kStride;
  if (first >= blob.frames) return HkxStatus::BadSection;
  const std::size_t in_block = std::min(kFramesPerBlock, blob.frames - first);

  std::vector<std::byte> masks(blob.mask_size, std::byte{0});
  std::vector<std::byte> channels;
  for (std::size_t track = 0; track < blob.tracks; ++track) {
    const auto status = encode_transform_track(source, first, in_block, track, options.static_tolerance, channels,
                                               masks.data() + track * 4);
    if (status != HkxStatus::Ok) return status;
  }

  std::vector<std::byte> float_channels;
  if (blob.float_tracks > 0) {
    pad4(channels);
    blob.float_block_offsets[block] = static_cast<std::uint32_t>(masks.size() + channels.size());
    const auto status =
        encode_float_tracks_block(source, first, in_block, options.static_tolerance, masks, float_channels);
    if (status != HkxStatus::Ok) return status;
  }

  blob.data.insert(blob.data.end(), masks.begin(), masks.end());
  blob.data.insert(blob.data.end(), channels.begin(), channels.end());
  blob.data.insert(blob.data.end(), float_channels.begin(), float_channels.end());
  return HkxStatus::Ok;
}

}

HkxStatus encode_spline_blob(const HkxInterleavedAnimation& animation, const HkxSplineOptions& options,
                             HkxSplineBlob& out) {
  out = HkxSplineBlob{};
  if (!valid_spline_inputs(animation, options)) return HkxStatus::BadSection;
  const HkxInterleavedAnimation source = duplicate_single_frame(animation);
  if (!finite_samples(source)) return HkxStatus::BadSection;

  HkxSplineBlob blob;
  blob.tracks = source.track_count;
  blob.float_tracks = source.float_track_count;
  blob.frames = source.frame_count;
  blob.max_frames_per_block = kFramesPerBlock;
  blob.mask_size = align_up(source.track_count * 4 + source.float_track_count, 4);
  blob.blocks = (blob.frames - 2) / kStride + 1;
  blob.duration = source.duration;
  blob.frame_duration = source.duration / static_cast<float>(blob.frames - 1);
  blob.block_duration = blob.frame_duration * static_cast<float>(kStride);
  if (!positive_finite(blob.frame_duration) || !positive_finite(blob.block_duration)) return HkxStatus::BadSection;
  blob.block_inverse_duration = 1.0f / blob.block_duration;
  if (!positive_finite(blob.block_inverse_duration)) return HkxStatus::BadSection;
  blob.block_offsets.assign(blob.blocks, 0);
  if (blob.float_tracks > 0) blob.float_block_offsets.assign(blob.blocks, 0);

  for (std::size_t block = 0; block < blob.blocks; ++block) {
    if (const auto status = encode_spline_block(source, options, block, blob); status != HkxStatus::Ok) return status;
  }

  out = std::move(blob);
  return HkxStatus::Ok;
}

}
