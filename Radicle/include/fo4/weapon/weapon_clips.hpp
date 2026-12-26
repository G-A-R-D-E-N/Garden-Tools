#pragma once

#include "fo4/hkx/animation_index.hpp"

#include <cstddef>
#include <string>
#include <string_view>
#include <vector>

namespace fo4::weapon {

// Requires the plugin and its masters as loose files; throws std::invalid_argument for an unknown plugin or weapon editor ID.
std::string weapon_clips_json(const hkx::AnimationSourceRequest& sources, std::string_view plugin,
                              std::string_view weapon);
std::vector<std::byte> read_weapon_clip(const hkx::AnimationSourceRequest& sources, std::string_view path);

}  // namespace fo4::weapon
