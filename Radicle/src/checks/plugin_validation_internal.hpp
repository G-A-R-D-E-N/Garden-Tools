#pragma once

#include "fo4/checks/plugin_validation.hpp"

#include <array>
#include <cctype>
#include <cstdint>
#include <string>
#include <string_view>

namespace fo4::checks::detail {

inline std::string ascii_lower(std::string_view text) {
  std::string out(text);
  for (auto& ch : out) {
    ch = static_cast<char>(std::tolower(static_cast<unsigned char>(ch)));
  }
  return out;
}

inline bool same_name(std::string_view left, std::string_view right) {
  return ascii_lower(left) == ascii_lower(right);
}

inline std::string editor_id_of(const fo4::Record& record) {
  for (const auto& subrecord : record.subrecords) {
    if (subrecord.signature != fo4::Signature::from_string("EDID")) continue;
    std::string out;
    out.reserve(subrecord.data.size());
    for (const auto byte : subrecord.data) {
      const auto ch = static_cast<char>(std::to_integer<std::uint8_t>(byte));
      if (ch == '\0') break;
      out.push_back(ch);
    }
    return out;
  }
  return {};
}

inline const fo4::Subrecord* find_subrecord(const fo4::Record& record,
                                            fo4::Signature signature) {
  for (const auto& subrecord : record.subrecords) {
    if (subrecord.signature == signature) return &subrecord;
  }
  return nullptr;
}

inline std::string hex_form_id(std::uint32_t value) {
  static constexpr std::array<char, 16> k_digits = {
      '0', '1', '2', '3', '4', '5', '6', '7',
      '8', '9', 'A', 'B', 'C', 'D', 'E', 'F'};
  std::string text;
  text.reserve(8);
  for (int shift = 28; shift >= 0; shift -= 4) {
    text.push_back(k_digits[(value >> shift) & 0xFu]);
  }
  return text;
}

}  // namespace fo4::checks::detail
