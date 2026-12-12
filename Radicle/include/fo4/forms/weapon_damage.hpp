#pragma once

#include "fo4/core/formid.hpp"
#include "fo4/plugin_core/container.hpp"

#include <cstdint>
#include <vector>

namespace fo4::forms {

struct WeaponDamageType {
  FormKey type{};
  std::uint32_t amount{0};
  FormKey curve_table{};
};

std::vector<WeaponDamageType> read_weapon_damage_types(const Plugin& plugin, const FormKey& key);

}
