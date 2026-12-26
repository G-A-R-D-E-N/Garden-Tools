#pragma once

#include <cstddef>
#include <cstdint>

namespace radicle_vocab_detail {

struct ValueRow {
  std::uint32_t value;
  const char* name;
};

template <std::size_t N>
const char* find_value(const ValueRow (&rows)[N], std::uint32_t value) {
  for (const auto& row : rows) {
    if (row.value == value) return row.name;
  }
  return nullptr;
}

const char* omod_vocab_name(std::uint32_t table, std::uint32_t value);

}  // namespace radicle_vocab_detail
