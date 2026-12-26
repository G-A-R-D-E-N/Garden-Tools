#pragma once

#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <optional>
#include <string>
#include <vector>

namespace fo4::binary {

inline std::uint8_t png_paeth(std::uint8_t a, std::uint8_t b, std::uint8_t c) {
  const int p = int{a} + int{b} - int{c};
  const int pa = std::abs(p - int{a});
  const int pb = std::abs(p - int{b});
  const int pc = std::abs(p - int{c});
  if (pa <= pb && pa <= pc) return a;
  return pb <= pc ? b : c;
}

// Requires previous and current to hold row_bytes bytes and values the filtered row without its filter byte.
inline std::optional<std::string> unfilter_png_row(std::uint8_t filter, const std::uint8_t* values, std::size_t row_bytes,
                                            std::size_t pixel_bytes, const std::vector<std::uint8_t>& previous,
                                            std::vector<std::uint8_t>& current) {
  for (std::size_t i = 0; i < row_bytes; ++i) {
    const std::uint8_t value = values[i];
    const std::uint8_t left = i >= pixel_bytes ? current[i - pixel_bytes] : 0;
    const std::uint8_t up = previous[i];
    const std::uint8_t corner = i >= pixel_bytes ? previous[i - pixel_bytes] : 0;
    switch (filter) {
      case 0: current[i] = value; break;
      case 1: current[i] = static_cast<std::uint8_t>(value + left); break;
      case 2: current[i] = static_cast<std::uint8_t>(value + up); break;
      case 3: current[i] = static_cast<std::uint8_t>(value + ((int{left} + int{up}) / 2)); break;
      case 4: current[i] = static_cast<std::uint8_t>(value + png_paeth(left, up, corner)); break;
      default: return "The PNG uses an unknown row filter";
    }
  }
  return std::nullopt;
}

}  // namespace fo4::binary
