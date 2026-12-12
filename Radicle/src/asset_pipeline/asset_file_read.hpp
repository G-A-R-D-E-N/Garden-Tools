#pragma once

#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <stdexcept>
#include <system_error>
#include <vector>

namespace fo4::archive::detail {

inline std::vector<std::uint8_t> read_file_u8(const std::filesystem::path& path) {
  std::ifstream in(path, std::ios::binary | std::ios::ate);
  if (!in) throw std::runtime_error("cannot open " + path.generic_string());
  const auto size = in.tellg();
  if (size < 0) throw std::runtime_error("cannot size " + path.generic_string());
  std::vector<std::uint8_t> bytes(static_cast<std::size_t>(size));
  in.seekg(0);
  if (!bytes.empty() && !in.read(reinterpret_cast<char*>(bytes.data()), static_cast<std::streamsize>(bytes.size()))) {
    throw std::runtime_error("cannot read " + path.generic_string());
  }
  return bytes;
}

inline bool path_is_inside(const std::filesystem::path& candidate, const std::filesystem::path& folder) {
  std::error_code ec;
  const auto relative =
      std::filesystem::weakly_canonical(candidate, ec).lexically_relative(std::filesystem::weakly_canonical(folder, ec));
  if (ec || relative.empty()) return false;
  return *relative.begin() != "..";
}

inline bool path_is_same(const std::filesystem::path& a, const std::filesystem::path& b) {
  std::error_code ec;
  return std::filesystem::weakly_canonical(a, ec) == std::filesystem::weakly_canonical(b, ec);
}

}  // namespace fo4::archive::detail
