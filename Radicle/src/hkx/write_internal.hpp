#pragma once

#include "fo4/hkx/animation.hpp"

#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>
#include <string_view>
#include <vector>

namespace fo4::hkx::detail {

constexpr std::size_t kPackfileHeaderSize = 0x40;
constexpr std::size_t kSectionHeaderSize = 0x40;
constexpr std::size_t kObjectAlign = 16;
constexpr std::size_t kSectionTableOffsetAt = 0x3E;

struct SectionMarks {
  std::array<std::size_t, 6> value{};
};

struct SectionPayload {
  std::vector<std::byte> bytes;
  SectionMarks marks;
};

// Invariant: a stored rotation is a unit quaternion, so a non-unit input is normalised and a zero one becomes identity.
// Constraint: each component is divided by the double length, so every quotient is at most one in magnitude.
inline std::optional<std::array<float, 4>> normalised_quaternion(const std::array<float, 4>& rotation) {
  const double length = std::sqrt(static_cast<double>(rotation[0]) * rotation[0] +
                                  static_cast<double>(rotation[1]) * rotation[1] +
                                  static_cast<double>(rotation[2]) * rotation[2] +
                                  static_cast<double>(rotation[3]) * rotation[3]);
  if (!(length > 0.0)) return std::array<float, 4>{0.0f, 0.0f, 0.0f, 1.0f};
  std::array<float, 4> out{};
  for (std::size_t axis = 0; axis < out.size(); ++axis) {
    out[axis] = static_cast<float>(static_cast<double>(rotation[axis]) / length);
    if (!std::isfinite(out[axis])) return std::nullopt;
  }
  return out;
}

std::size_t align_to(std::size_t value, std::size_t alignment);
void pad_filler(std::vector<std::byte>& out, std::size_t target);
std::size_t names_end(const HkxSection& names);
std::optional<std::size_t> ensure_class_name(HkxSection& names, std::string_view class_name, std::uint32_t signature);
std::optional<SectionMarks> section_marks(std::span<const std::byte> source, std::size_t index);
SectionPayload payload_of(const HkxSection& section);
HkxStatus finish_rebuild(std::span<const std::byte> source, const HkxPackfile& packfile, std::size_t table_at,
                         HkxAppend& out);

// Writes annotationTracks array header at `field` and appends track/annotation/string payloads and local fixups to `data`.
// Requires `field + 16 <= data.data.size()`; leaves `data` unchanged on validation failure.
HkxStatus append_annotation_tracks(HkxSection& data, std::size_t field,
                                   std::span<const HkxAnnotationTrack> tracks);

// Requires fixups already dropped for removed bytes; `by` wraps, so 0u - length moves offsets back.
inline void shift_data(HkxPackfile& packfile, std::uint32_t from, std::uint32_t by) {
  const auto shift = [from, by](std::uint32_t& value) {
    if (value >= from) value += by;
  };
  HkxSection& data = packfile.sections[packfile.data_section];
  for (HkxLocalFixup& fixup : data.local_fixups) {
    shift(fixup.source);
    shift(fixup.destination);
  }
  for (HkxRemoteFixup& fixup : data.virtual_fixups) shift(fixup.source);
  for (HkxRemoteFixup& fixup : data.global_fixups) shift(fixup.source);
  for (HkxSection& section : packfile.sections) {
    for (HkxRemoteFixup& fixup : section.global_fixups) {
      if (fixup.section == packfile.data_section) shift(fixup.destination);
    }
  }
  if (packfile.contents_section && *packfile.contents_section == packfile.data_section) {
    shift(packfile.contents_offset);
  }
}

// Requires that nothing outside [begin, end) points into it; drops the fixups it holds and closes the gap.
inline void cut_data(HkxPackfile& packfile, std::uint32_t begin, std::uint32_t end) {
  HkxSection& data = packfile.sections[packfile.data_section];
  data.data.erase(data.data.begin() + begin, data.data.begin() + end);
  const auto leaves = [begin, end](std::uint32_t source) { return source >= begin && source < end; };
  std::erase_if(data.local_fixups, [&](const HkxLocalFixup& fixup) { return leaves(fixup.source); });
  std::erase_if(data.virtual_fixups, [&](const HkxRemoteFixup& fixup) { return leaves(fixup.source); });
  std::erase_if(data.global_fixups, [&](const HkxRemoteFixup& fixup) { return leaves(fixup.source); });
  shift_data(packfile, end, 0u - (end - begin));
}

}  // namespace fo4::hkx::detail
