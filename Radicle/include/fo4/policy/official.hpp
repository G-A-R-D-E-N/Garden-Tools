#pragma once

#include <span>
#include <string_view>

namespace fo4::policy {

enum class OfficialEdition { og_ng, ae };

inline constexpr std::string_view k_base_game_plugin = "Fallout4.esm";

std::span<const std::string_view> official_dlc_plugins(OfficialEdition edition = OfficialEdition::ae);
std::span<const std::string_view> official_master_plugins(OfficialEdition edition = OfficialEdition::ae);
std::span<const std::string_view> official_previs_baseline_masters();
std::span<const std::string_view> official_archive_stems(OfficialEdition edition = OfficialEdition::ae);

bool is_creation_club_plugin_name(std::string_view name);
bool is_official_master_plugin_name(std::string_view name);
bool is_official_plugin_name(std::string_view name);

bool is_creation_club_archive_name(std::string_view name);
bool is_official_archive_name(std::string_view name);

}  // namespace fo4::policy
