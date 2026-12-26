#pragma once

#include <span>
#include <string_view>

namespace fo4::archive {

// Returns one of nif, swf, textures, materials, audio, hkx, scripts, ba2, fomod or other for a Data-relative path; folds case and slashes.
std::string_view classify_asset_path(std::string_view relative_path);

// Returns every category classify_asset_path can answer, in display order.
std::span<const std::string_view> asset_categories();

}  // namespace fo4::archive
