#pragma once

#include <fo4/avm1/avm1.hpp>

#include <cstddef>
#include <cstdint>
#include <initializer_list>
#include <string_view>
#include <vector>

namespace fo4::avm1_test_helpers {

using Bytes = std::vector<std::uint8_t>;

inline Bytes cat(std::initializer_list<Bytes> parts) {
  Bytes out;
  for (const Bytes& part : parts) {
    out.insert(out.end(), part.begin(), part.end());
  }
  return out;
}

inline void append(Bytes& out, const Bytes& part) {
  out.insert(out.end(), part.begin(), part.end());
}

inline Bytes str(std::string_view text) {
  Bytes out(text.begin(), text.end());
  out.push_back(0);
  return out;
}

inline Bytes rec(std::uint8_t code, const Bytes& payload) {
  Bytes out{code};
  if (code >= 0x80) {
    out.push_back(static_cast<std::uint8_t>(payload.size() & 0xFFu));
    out.push_back(static_cast<std::uint8_t>(payload.size() >> 8));
  }
  append(out, payload);
  return out;
}

inline Bytes text_value(std::string_view text) {
  Bytes out{0x00};
  append(out, str(text));
  return out;
}

inline Bytes int_value(std::uint32_t value) {
  Bytes out{0x07};
  for (unsigned shift = 0; shift < 32; shift += 8) {
    out.push_back(static_cast<std::uint8_t>(value >> shift));
  }
  return out;
}

inline Bytes push(std::initializer_list<Bytes> values) {
  Bytes payload;
  for (const Bytes& value : values) {
    append(payload, value);
  }
  return rec(0x96, payload);
}

inline fo4::avm1::Avm1Stream decode(const Bytes& input) {
  std::vector<std::byte> bytes;
  bytes.reserve(input.size());
  for (const std::uint8_t value : input) {
    bytes.push_back(static_cast<std::byte>(value));
  }
  return fo4::avm1::decode_actions(bytes);
}

} // namespace fo4::avm1_test_helpers
