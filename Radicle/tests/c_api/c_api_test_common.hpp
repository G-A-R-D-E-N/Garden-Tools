#pragma once

#include <gtest/gtest.h>
#include <algorithm>
#include <array>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <memory>
#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <vector>
#include "fo4/c_api.h"

namespace fo4::capi_test {

inline const std::uint8_t* as_u8(const std::vector<std::byte>& bytes) {
  return reinterpret_cast<const std::uint8_t*>(bytes.data());
}

inline std::string take_text(std::uint8_t* bytes, std::size_t size) {
  std::string text;
  if (bytes && size != 0) {
    text.assign(reinterpret_cast<const char*>(bytes), size);
  }
  radicle_free_bytes(bytes);
  return text;
}

inline void write_bytes_file(const std::filesystem::path& path, const std::vector<std::byte>& bytes) {
  std::ofstream out(path, std::ios::binary | std::ios::trunc);
  if (!bytes.empty()) {
    out.write(reinterpret_cast<const char*>(bytes.data()), static_cast<std::streamsize>(bytes.size()));
  }
}

}  // namespace fo4::capi_test
