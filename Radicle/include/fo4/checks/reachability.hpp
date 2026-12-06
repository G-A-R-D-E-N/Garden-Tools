#pragma once

#include "fo4/plugin_core/container.hpp"
#include "fo4/core/signature.hpp"

#include <cstddef>
#include <span>
#include <vector>

namespace fo4 {

struct UnreachableRecord {
  FormKey key;
  Signature signature{};
};

std::vector<UnreachableRecord> find_unreachable(std::span<const Plugin* const> load_order,
                                                std::size_t plugin_index);

}  // namespace fo4
