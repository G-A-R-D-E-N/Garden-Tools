#pragma once

#include "byte_helpers.hpp"
#include "fo4/plugin/mutation.hpp"
#include "fo4/plugin/writer.hpp"
#include "fo4/plugin_core/reader.hpp"
#include "fo4/plugin_core/subrecord_ops.hpp"
#include "fo4/schema/formlink_lists.hpp"
#include "fo4/schema/scalar.hpp"
#include "plugin_bytes.hpp"

#include <gtest/gtest.h>

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <initializer_list>
#include <optional>
#include <span>
#include <stdexcept>
#include <string>
#include <string_view>
#include <vector>

namespace fo4::test::esm {

using Bytes = std::vector<std::byte>;
using fo4::test::ByteWriter;
using fo4::test::u32_bytes;
using fo4::test::zstr;

inline Bytes u8(std::uint8_t value) { return Bytes{std::byte{value}}; }
inline Bytes i8(std::int8_t value) { return Bytes{std::byte{static_cast<std::uint8_t>(value)}}; }

inline Bytes u16_bytes(std::uint16_t value) {
  ByteWriter out;
  out.u16(value);
  return out.bytes;
}

inline Bytes u32(std::uint32_t value) { return u32_bytes(value); }

inline Bytes f32_bytes(float value) {
  ByteWriter out;
  out.f32(value);
  return out.bytes;
}

inline Bytes f32(float value) { return f32_bytes(value); }

inline Bytes words(std::initializer_list<std::uint32_t> values) {
  ByteWriter out;
  for (const auto value : values) out.u32(value);
  return out.bytes;
}

inline Bytes floats(std::initializer_list<float> values) {
  ByteWriter out;
  for (const auto value : values) out.f32(value);
  return out.bytes;
}

inline Bytes zeros(std::size_t size) { return Bytes(size, std::byte{0}); }

inline Bytes join(std::initializer_list<Bytes> parts) {
  Bytes out;
  for (const auto& part : parts) out.insert(out.end(), part.begin(), part.end());
  return out;
}

inline std::string label_of(std::uint32_t value) {
  std::string out;
  for (int shift = 0; shift < 32; shift += 8) out.push_back(static_cast<char>(value >> shift));
  return out;
}

inline fo4::Signature sig(std::string_view text) { return fo4::Signature::from_string(text); }

inline fo4::Plugin reparse(const fo4::Plugin& plugin) {
  return fo4::read_plugin(fo4::write_plugin(plugin), "Patch.esp");
}

inline void write_tes4(ByteWriter& out, std::initializer_list<std::string_view> masters = {},
                       std::uint32_t record_count = 0, std::uint32_t next_object_id = 0x900,
                       float version = 1.0f, std::uint32_t flags = 0,
                       std::uint16_t form_version = 131) {
  const auto tes4 = fo4::test::begin_record(out, "TES4", flags, 0, form_version);
  ByteWriter hedr;
  hedr.f32(version);
  hedr.u32(record_count);
  hedr.u32(next_object_id);
  fo4::test::write_subrecord(out, "HEDR", hedr.bytes);
  for (const auto master : masters) {
    fo4::test::write_subrecord(out, "MAST", zstr(master));
    fo4::test::write_subrecord(out, "DATA", Bytes(8, std::byte{0}));
  }
  fo4::test::end_record(out, tes4);
}

}  // namespace fo4::test::esm
