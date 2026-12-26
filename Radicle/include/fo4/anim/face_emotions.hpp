#pragma once

#include <cstddef>
#include <cstdint>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace fo4::anim {

inline constexpr std::string_view k_face_emotions_asset_path = "Misc\\FaceEmotions.bin";
inline constexpr std::uint32_t k_face_emotions_magic = 0x57A7FACEu;
inline constexpr std::uint32_t k_face_emotions_version = 2;
inline constexpr std::uint32_t k_face_emotions_record_size = 24;
inline constexpr std::size_t k_face_emotions_slot_count = 54;

// Invariant: weights is row-major, names.size() * k_face_emotions_slot_count floats; a column is a face expression slot, and slots below 49 share the head .tri morph order of lip_face_morph_name.
struct FaceEmotions {
  std::vector<std::string> names;
  std::vector<float> weights;

  std::span<const float> row(std::size_t index) const {
    return std::span<const float>(weights).subspan(index * k_face_emotions_slot_count, k_face_emotions_slot_count);
  }

  bool operator==(const FaceEmotions&) const = default;
};

// Constraint: the trailing record block is size-checked but not decoded; throws fo4::parse_error on any layout mismatch.
FaceEmotions parse_face_emotions(std::span<const std::byte> bytes);

}  // namespace fo4::anim
