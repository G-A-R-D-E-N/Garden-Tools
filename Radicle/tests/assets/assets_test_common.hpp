#pragma once

#include <algorithm>
#include <cctype>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <string>
#include <vector>

namespace fo4::test::assets_common {

inline std::string lower(std::string text) {
  std::transform(text.begin(), text.end(), text.begin(),
                 [](unsigned char ch) { return static_cast<char>(std::tolower(ch)); });
  return text;
}

inline bool is_nif(const std::string& path) {
  return std::filesystem::path(lower(path)).extension() == ".nif";
}

inline bool has_suffix(const std::string& text, const char* suffix) {
  const std::string tail = lower(suffix);
  const std::string value = lower(text);
  return value.size() >= tail.size() &&
         value.compare(value.size() - tail.size(), tail.size(), tail) == 0;
}

inline std::uint32_t u32_at(const std::vector<std::byte>& bytes, std::size_t at) {
  std::uint32_t value = 0;
  for (std::size_t i = 0; i < 4; ++i) {
    value |= static_cast<std::uint32_t>(std::to_integer<std::uint8_t>(bytes[at + i])) << (i * 8u);
  }
  return value;
}

inline bool has_packfile_magic(const std::vector<std::byte>& bytes, std::size_t offset = 0) {
  static constexpr std::uint8_t k_magic[4] = {0x57, 0xE0, 0xE0, 0x57};
  if (bytes.size() < offset + 4) return false;
  for (std::size_t i = 0; i < 4; ++i) {
    if (std::to_integer<std::uint8_t>(bytes[offset + i]) != k_magic[i]) return false;
  }
  return true;
}

inline std::vector<std::size_t> packfile_starts(const std::vector<std::byte>& bytes) {
  std::vector<std::size_t> starts;
  for (std::size_t offset = 0; offset + 8 <= bytes.size(); ++offset) {
    if (has_packfile_magic(bytes, offset) &&
        std::to_integer<std::uint8_t>(bytes[offset + 4]) == 0x10 &&
        std::to_integer<std::uint8_t>(bytes[offset + 5]) == 0xC0 &&
        std::to_integer<std::uint8_t>(bytes[offset + 6]) == 0xC0 &&
        std::to_integer<std::uint8_t>(bytes[offset + 7]) == 0x10) {
      starts.push_back(offset);
    }
  }
  return starts;
}

inline std::vector<std::byte> read_binary_file(const std::filesystem::path& path) {
  std::ifstream stream(path, std::ios::binary);
  std::vector<std::byte> bytes;
  char buffer[4096];
  while (stream.read(buffer, sizeof(buffer)) || stream.gcount() > 0) {
    const auto count = static_cast<std::size_t>(stream.gcount());
    const auto base = bytes.size();
    bytes.resize(base + count);
    for (std::size_t i = 0; i < count; ++i) {
      bytes[base + i] = static_cast<std::byte>(static_cast<unsigned char>(buffer[i]));
    }
  }
  return bytes;
}

}  // namespace fo4::test::assets_common
