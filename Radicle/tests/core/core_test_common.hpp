#pragma once

#include "byte_helpers.hpp"
#include "plugin_bytes.hpp"
#include "fo4/plugin_core/reader.hpp"
#include "fo4/plugin/writer.hpp"
#include "fo4/plugin/mutation.hpp"

#include <gtest/gtest.h>

#include <algorithm>
#include <array>
#include <chrono>
#include <cstdlib>
#include <initializer_list>
#include <memory>
#include <optional>
#include <set>
#include <sstream>
#include <stdexcept>
#include <unordered_map>
#include <unordered_set>

namespace fo4::test::core_common {

inline void put_u8(std::vector<std::byte>& out, std::uint32_t value) {
  out.push_back(static_cast<std::byte>(value & 0xFFU));
}

inline void put_u16(std::vector<std::byte>& out, std::uint32_t value) {
  put_u8(out, value & 0xFFU);
  put_u8(out, (value >> 8) & 0xFFU);
}

inline void put_u32(std::vector<std::byte>& out, std::uint32_t value) {
  put_u16(out, value & 0xFFFFU);
  put_u16(out, value >> 16);
}

inline void put_u64(std::vector<std::byte>& out, std::uint64_t value) {
  put_u32(out, static_cast<std::uint32_t>(value & 0xFFFFFFFFULL));
  put_u32(out, static_cast<std::uint32_t>(value >> 32));
}

inline void put_f32(std::vector<std::byte>& out, float value) {
  std::uint32_t bits = 0U;
  std::memcpy(&bits, &value, sizeof(bits));
  put_u32(out, bits);
}

inline void put_wstring(std::vector<std::byte>& out, const std::string& text) {
  put_u16(out, static_cast<std::uint32_t>(text.size()));
  for (const char ch : text) {
    put_u8(out, static_cast<unsigned char>(ch));
  }
}

inline void patch_u32(std::vector<std::byte>& out, std::size_t offset, std::uint32_t value) {
  out[offset] = static_cast<std::byte>(value & 0xFFU);
  out[offset + 1] = static_cast<std::byte>((value >> 8) & 0xFFU);
  out[offset + 2] = static_cast<std::byte>((value >> 16) & 0xFFU);
  out[offset + 3] = static_cast<std::byte>((value >> 24) & 0xFFU);
}

inline std::string zstr_string(std::string_view text) {
  std::string out{text};
  out.push_back('\0');
  return out;
}

inline std::vector<std::byte> u32s_bytes(std::initializer_list<std::uint32_t> values) {
  fo4::test::ByteWriter out;
  for (const auto value : values) {
    out.u32(value);
  }
  return out.bytes;
}

inline std::uint32_t read_u32_le(std::span<const std::byte> data, std::size_t offset = 0) {
  std::uint32_t value = 0;
  std::memcpy(&value, data.data() + offset, sizeof(value));
  return value;
}

inline const fo4::Subrecord* find_sub(const fo4::Record& record, fo4::Signature sig) {
  for (const auto& sub : record.subrecords) {
    if (sub.signature == sig) {
      return &sub;
    }
  }
  return nullptr;
}

inline const fo4::Subrecord* find_sub(const fo4::Record& record, std::string_view sig) {
  return find_sub(record, fo4::Signature::from_string(sig));
}

inline void write_tes4(fo4::test::ByteWriter& out,
                       std::initializer_list<std::string_view> masters = {},
                       std::uint32_t record_count = 1,
                       std::uint32_t next_form_id = 0x800,
                       std::uint32_t flags = 0,
                       float version = 1.0f) {
  const auto tes4 = fo4::test::begin_record(out, "TES4", flags, 0);
  fo4::test::ByteWriter hedr;
  hedr.f32(version);
  hedr.u32(record_count);
  hedr.u32(next_form_id);
  fo4::test::write_subrecord(out, "HEDR", hedr.bytes);
  for (const auto master : masters) {
    fo4::test::write_subrecord(out, "MAST", fo4::test::zstr(master));
    fo4::test::write_subrecord(out, "DATA", std::vector<std::byte>(8, std::byte{0}));
  }
  fo4::test::end_record(out, tes4);
}

inline void write_binary_file(const std::filesystem::path& path,
                              std::span<const std::byte> bytes) {
  std::filesystem::create_directories(path.parent_path());
  std::ofstream out(path, std::ios::binary | std::ios::trunc);
  out.write(reinterpret_cast<const char*>(bytes.data()),
            static_cast<std::streamsize>(bytes.size()));
}

}  // namespace fo4::test::core_common
