#pragma once

#include <cstddef>
#include <cstdint>
#include <string>
#include <string_view>

#include "fo4/archive/assets.hpp"

namespace fo4::audio {

inline constexpr std::size_t k_voice_page_limit = 1000;

// Invariant: the key ignores the load-order byte of the form ID and the voice type, since one response has one subtitle.
std::string voice_line_key(std::string_view plugin, std::uint32_t form_id, std::uint32_t response);

// Constraint: lines_json is empty or an object of voice_line_key to subtitle text; a malformed argument throws std::invalid_argument.
std::string list_voice_files_json(const archive::AssetResolver& assets, std::string_view query_json,
                                  std::string_view lines_json = {});

}  // namespace fo4::audio
