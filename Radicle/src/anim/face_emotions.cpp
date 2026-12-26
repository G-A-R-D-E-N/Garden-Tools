#include "fo4/anim/face_emotions.hpp"

#include "fo4/binary/cursor.hpp"
#include "fo4/core/error.hpp"

#include <cmath>
#include <cstring>

namespace fo4::anim {

namespace {

constexpr std::size_t k_header_size = 20;

[[noreturn]] void fail(std::size_t offset, const char* message) {
  throw parse_error(offset, message);
}

}  // namespace

FaceEmotions parse_face_emotions(std::span<const std::byte> bytes) {
  binary::Cursor cursor(bytes);
  if (cursor.read_u32() != k_face_emotions_magic) fail(0, "not a FaceEmotions file");
  if (cursor.read_u32() != k_face_emotions_version) fail(4, "unsupported FaceEmotions version");
  if (cursor.read_u32() != k_face_emotions_record_size) fail(8, "unsupported FaceEmotions record size");
  const std::uint64_t row_count = cursor.read_u32();
  const std::uint64_t weights_offset = cursor.read_u32();

  const std::uint64_t weights_bytes = row_count * k_face_emotions_slot_count * sizeof(float);
  const std::uint64_t offsets_offset = weights_offset + weights_bytes;
  const std::uint64_t records_offset = offsets_offset + (row_count + 1) * sizeof(std::uint32_t);
  if (weights_offset < k_header_size || records_offset > bytes.size()) fail(12, "FaceEmotions sections run past the end of the file");

  FaceEmotions result;
  result.names.reserve(static_cast<std::size_t>(row_count));
  for (std::uint64_t i = 0; i < row_count; ++i) {
    const auto start = cursor.position();
    if (start >= weights_offset) fail(start, "FaceEmotions name table ends before the last name");
    const auto* text = reinterpret_cast<const char*>(bytes.data() + start);
    const auto limit = static_cast<std::size_t>(weights_offset) - start;
    const auto* end = static_cast<const char*>(std::memchr(text, 0, limit));
    if (end == nullptr) fail(start, "FaceEmotions name is not terminated");
    const auto length = static_cast<std::size_t>(end - text);
    result.names.emplace_back(text, length);
    cursor.seek(start + length + 1);
  }
  for (auto pad = cursor.position(); pad < weights_offset; ++pad) {
    if (bytes[pad] != std::byte{0}) fail(pad, "FaceEmotions name table has trailing data");
  }

  cursor.seek(static_cast<std::size_t>(weights_offset));
  result.weights.resize(static_cast<std::size_t>(row_count * k_face_emotions_slot_count));
  for (auto& weight : result.weights) {
    weight = cursor.read_f32();
    if (!std::isfinite(weight)) fail(cursor.position() - sizeof(float), "FaceEmotions weight is not finite");
  }

  std::uint32_t previous = 0;
  for (std::uint64_t i = 0; i <= row_count; ++i) {
    const auto at = cursor.position();
    const auto value = cursor.read_u32();
    if ((i == 0 && value != 0) || value < previous) fail(at, "FaceEmotions record offsets are not ascending from zero");
    previous = value;
  }
  if (records_offset + static_cast<std::uint64_t>(previous) * k_face_emotions_record_size != bytes.size()) {
    fail(records_offset, "FaceEmotions record block does not match the file size");
  }
  return result;
}

}  // namespace fo4::anim
