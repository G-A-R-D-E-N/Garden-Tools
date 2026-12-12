#include "fo4/save/map_markers.hpp"

#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>
#include <vector>

namespace fo4::save {

namespace {

constexpr std::uint32_t k_change_form_flags = 0x00000001U;
constexpr std::uint32_t k_change_refr_move = 0x00000002U;
constexpr std::uint32_t k_change_refr_havok_move = 0x00000004U;
constexpr std::uint32_t k_change_refr_cell_changed = 0x00000008U;
constexpr std::uint32_t k_change_refr_scale = 0x00000010U;
constexpr std::uint32_t k_change_refr_base_object = 0x00000080U;
constexpr std::uint32_t k_change_refr_promoted = 0x02000000U;
constexpr std::uint32_t k_change_refr_extra_data = 0x0A6021C40U;

constexpr std::size_t k_initial_type_4_size = 27U;
constexpr std::size_t k_initial_type_5_size = 31U;
constexpr std::size_t k_initial_type_6_size = 34U;
constexpr std::size_t k_form_flags_size = 6U;
constexpr std::size_t k_ref_id_size = 3U;
constexpr std::size_t k_scale_size = 4U;
constexpr std::size_t k_max_extra_data_entries = 1024U;

constexpr std::uint8_t k_ref_id_type_created = 3U;

struct BodyReader {
  std::span<const std::byte> body;
  std::size_t offset{0};

  bool skip(std::size_t count) noexcept {
    if (count > body.size() - offset) {
      return false;
    }
    offset += count;
    return true;
  }

  bool read_u8(std::uint8_t& out) noexcept {
    if (offset >= body.size()) {
      return false;
    }
    out = std::to_integer<std::uint8_t>(body[offset]);
    ++offset;
    return true;
  }

  bool read_vsval(std::uint32_t& out) noexcept {
    std::uint8_t first = 0;
    if (!read_u8(first)) {
      return false;
    }
    if ((first & 0x01U) == 0U) {
      out = static_cast<std::uint32_t>(first >> 1);
      return true;
    }
    if ((first & 0x02U) == 0U) {
      out = static_cast<std::uint32_t>(first >> 2);
      return true;
    }
    if ((first & 0x04U) == 0U) {
      out = static_cast<std::uint32_t>(first >> 3);
      return true;
    }
    if (body.size() - offset < 3U) {
      return false;
    }
    const auto second = std::to_integer<std::uint32_t>(body[offset]);
    const auto third = std::to_integer<std::uint32_t>(body[offset + 1U]);
    const auto fourth = std::to_integer<std::uint32_t>(body[offset + 2U]);
    offset += 3U;
    out = (static_cast<std::uint32_t>(first) >> 4) | (second << 4) | (third << 12) | (fourth << 20);
    return true;
  }
};

std::size_t initial_data_size(std::uint32_t change_flags, std::uint8_t ref_id_type) noexcept {
  if (ref_id_type == k_ref_id_type_created) {
    return k_initial_type_5_size;
  }
  if ((change_flags & (k_change_refr_promoted | k_change_refr_cell_changed)) != 0U) {
    return k_initial_type_6_size;
  }
  if ((change_flags & (k_change_refr_havok_move | k_change_refr_move)) != 0U) {
    return k_initial_type_4_size;
  }
  return 0U;
}

std::optional<std::uint8_t> marker_flags(std::span<const std::byte> body,
                                         std::uint32_t change_flags,
                                         std::uint8_t ref_id_type) noexcept {
  BodyReader in{body};
  if (!in.skip(initial_data_size(change_flags, ref_id_type))) {
    return std::nullopt;
  }
  if ((change_flags & k_change_refr_havok_move) != 0U) {
    std::uint32_t havok_size = 0;
    if (!in.read_vsval(havok_size) || !in.skip(havok_size)) {
      return std::nullopt;
    }
  }
  if ((change_flags & k_change_form_flags) != 0U && !in.skip(k_form_flags_size)) {
    return std::nullopt;
  }
  if ((change_flags & k_change_refr_base_object) != 0U && !in.skip(k_ref_id_size)) {
    return std::nullopt;
  }
  if ((change_flags & k_change_refr_scale) != 0U && !in.skip(k_scale_size)) {
    return std::nullopt;
  }
  if ((change_flags & k_change_refr_extra_data) == 0U) {
    return std::nullopt;
  }
  std::uint32_t count = 0;
  if (!in.read_vsval(count) || count == 0U || count > k_max_extra_data_entries) {
    return std::nullopt;
  }
  std::uint8_t type = 0;
  if (!in.read_u8(type) || type != k_extra_data_type_map_marker) {
    return std::nullopt;
  }
  std::uint8_t flags = 0;
  if (!in.read_u8(flags)) {
    return std::nullopt;
  }
  return flags;
}

}  // namespace

std::vector<SavedMapMarker> read_saved_map_markers(std::span<const std::byte> file_bytes,
                                                    const SaveFile& save) {
  std::vector<SavedMapMarker> markers;
  for (const auto& form : save.change_forms) {
    if (form.form_type != 0U || form.is_compressed()) {
      continue;
    }
    const auto body = SaveFile::change_form_bytes(file_bytes, form);
    if (body.size() != form.stored_length) {
      continue;
    }
    const auto flags = marker_flags(body, form.change_flags, form.ref_id_type());
    if (!flags.has_value()) {
      continue;
    }
    markers.push_back(SavedMapMarker{resolve_ref_id(form.ref_id, save.form_id_array), *flags});
  }
  return markers;
}

std::optional<SavedMapMarker> find_saved_map_marker(std::span<const std::byte> file_bytes,
                                                    const SaveFile& save,
                                                    std::uint32_t form_id) {
  for (const auto& marker : read_saved_map_markers(file_bytes, save)) {
    if (marker.form_id == form_id) {
      return marker;
    }
  }
  return std::nullopt;
}

}  // namespace fo4::save
