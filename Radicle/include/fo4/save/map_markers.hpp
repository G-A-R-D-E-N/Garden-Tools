#pragma once

#include "fo4/save/save_file.hpp"

#include <cstdint>
#include <optional>
#include <span>
#include <vector>

namespace fo4::save {

inline constexpr std::uint8_t k_extra_data_type_map_marker = 0x2CU;
inline constexpr std::uint8_t k_marker_flag_visible = 0x01U;
inline constexpr std::uint8_t k_marker_flag_can_travel_to = 0x02U;

struct SavedMapMarker {
  std::uint32_t form_id{0};
  std::uint8_t flags{0};

  bool has_flag(std::uint8_t flag) const noexcept { return (flags & flag) != 0U; }
  bool visible() const noexcept { return has_flag(k_marker_flag_visible); }
  bool can_travel_to() const noexcept { return has_flag(k_marker_flag_can_travel_to); }
  bool discovered() const noexcept { return visible() && can_travel_to(); }
};

std::vector<SavedMapMarker> read_saved_map_markers(std::span<const std::byte> file_bytes,
                                                    const SaveFile& save);

std::optional<SavedMapMarker> find_saved_map_marker(std::span<const std::byte> file_bytes,
                                                    const SaveFile& save,
                                                    std::uint32_t form_id);

}  // namespace fo4::save
