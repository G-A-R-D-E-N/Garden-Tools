#pragma once

#include "fo4/plugin_core/container.hpp"
#include "fo4/vehicle/vehicle_model.hpp"

#include <cstddef>
#include <span>
#include <string_view>

namespace fo4::vehicle {

FormKey write_vehicle_furniture(Plugin& destination, const Plugin& chairs, std::string_view chair_editor_id,
                                const Project& project, std::span<const std::byte> nif);

}
