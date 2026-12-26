#pragma once

#include "fo4/plugin/navmesh_structure.hpp"
#include "fo4/plugin_core/record_edit.hpp"
#include "fo4/plugin_core/reader.hpp"
#include "fo4/schema/scalar.hpp"

#include <cstddef>
#include <cstdint>
#include <cstring>
#include <vector>

namespace fo4::navmesh_detail {

using Row = std::vector<std::byte>;

inline constexpr auto k_navm = Signature::from_string("NAVM");
inline constexpr auto k_refr = Signature::from_string("REFR");

template <class T> T load(const Row& row, std::size_t at) {
  T value{};
  std::memcpy(&value, row.data() + at, sizeof value);
  return value;
}

template <class T> void store(Row& row, std::size_t at, const T& value) {
  std::memcpy(row.data() + at, &value, sizeof value);
}

inline void require_target(Plugin& plugin, const FormKey& target, Signature expected, const char* message) {
  if (target.owner().empty() || target.local().value() == 0) throw schema::ScalarError(message);
  if (target.owner() == plugin.key) {
    const auto* found = find_record(plugin, target);
    if (!found || found->header.signature != expected) throw schema::ScalarError(message);
  }
}

inline std::uint32_t raw_link(Plugin& plugin, const FormKey& target) {
  return static_cast<std::uint32_t>(encode_plugin_form_id(target, plugin_form_id_context(plugin)).value());
}

}
