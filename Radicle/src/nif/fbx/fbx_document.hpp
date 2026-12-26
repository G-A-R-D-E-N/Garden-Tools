#pragma once

#include <cstddef>
#include <cstdint>
#include <span>
#include <string>
#include <string_view>
#include <variant>
#include <vector>

namespace fo4::nif::fbx_detail {

struct Raw {
  std::vector<std::byte> bytes;
};

struct Bools {
  std::vector<std::uint8_t> values;
};

using Value = std::variant<bool, char, std::int16_t, std::int32_t, std::int64_t, float, double, std::int8_t,
                           std::string, Raw, Bools, std::vector<std::int8_t>, std::vector<std::int32_t>,
                           std::vector<std::int64_t>, std::vector<float>, std::vector<double>>;

struct Element {
  std::string id;
  std::vector<Value> props;
  std::vector<Element> children;

  const Element* child(std::string_view name) const;
};

struct Document {
  std::uint32_t version{0};
  Element root;
};

// Requires binary FBX 7.1 or later; throws std::runtime_error for anything else.
Document parse_document(std::span<const std::byte> bytes);

// Writes the 32-bit record layout, so version must be below 7500.
std::vector<std::byte> write_document(const Element& root, std::uint32_t version);

}
