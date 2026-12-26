#include "fo4/policy/official.hpp"

#include <algorithm>
#include <array>
#include <cctype>
#include <string>

namespace fo4::policy {
namespace {

constexpr std::size_t k_official_dlc_og_ng_count = 7;
constexpr std::size_t k_official_master_og_ng_count = 8;
constexpr std::size_t k_official_archive_og_ng_count = 8;

constexpr std::array<std::string_view, 8> k_official_dlc_ae{
    "DLCRobot.esm",
    "DLCworkshop01.esm",
    "DLCCoast.esm",
    "DLCworkshop02.esm",
    "DLCworkshop03.esm",
    "DLCNukaWorld.esm",
    "DLCUltraHighResolution.esm",
    "DLCDummy10thAnniversary.esm",
};

constexpr std::array<std::string_view, 9> k_official_masters_ae{
    "Fallout4.esm",
    "DLCRobot.esm",
    "DLCworkshop01.esm",
    "DLCCoast.esm",
    "DLCworkshop02.esm",
    "DLCworkshop03.esm",
    "DLCNukaWorld.esm",
    "DLCUltraHighResolution.esm",
    "DLCDummy10thAnniversary.esm",
};

constexpr std::array<std::string_view, 6> k_previs_baseline_masters{
    "Fallout4.esm",
    "DLCRobot.esm",
    "DLCworkshop01.esm",
    "DLCCoast.esm",
    "DLCworkshop03.esm",
    "DLCNukaWorld.esm",
};

constexpr std::array<std::string_view, 9> k_official_archive_stems_ae{
    "fallout4",
    "dlcrobot",
    "dlccoast",
    "dlcworkshop01",
    "dlcworkshop02",
    "dlcworkshop03",
    "dlcnukaworld",
    "dlcultrahighresolution",
    "dlcdummy10thanniversary",
};

std::string_view basename_view(std::string_view name) {
  const auto slash = name.find_last_of("/\\");
  return slash == std::string_view::npos ? name : name.substr(slash + 1);
}

std::string ascii_lower(std::string_view value) {
  std::string out(value);
  std::transform(out.begin(), out.end(), out.begin(), [](unsigned char ch) {
    return static_cast<char>(std::tolower(ch));
  });
  return out;
}

bool is_ascii_alpha(char ch) {
  return std::isalpha(static_cast<unsigned char>(ch)) != 0;
}

bool is_ascii_digit(char ch) {
  return std::isdigit(static_cast<unsigned char>(ch)) != 0;
}

}  // namespace

std::span<const std::string_view> official_dlc_plugins(OfficialEdition edition) {
  const std::span<const std::string_view> names{k_official_dlc_ae};
  return names.first(edition == OfficialEdition::ae ? k_official_dlc_ae.size() : k_official_dlc_og_ng_count);
}

std::span<const std::string_view> official_master_plugins(OfficialEdition edition) {
  const std::span<const std::string_view> names{k_official_masters_ae};
  return names.first(edition == OfficialEdition::ae ? k_official_masters_ae.size() : k_official_master_og_ng_count);
}

std::span<const std::string_view> official_previs_baseline_masters() {
  return std::span<const std::string_view>{k_previs_baseline_masters};
}

std::span<const std::string_view> official_archive_stems(OfficialEdition edition) {
  const std::span<const std::string_view> stems{k_official_archive_stems_ae};
  return stems.first(edition == OfficialEdition::ae ? k_official_archive_stems_ae.size()
                                                    : k_official_archive_og_ng_count);
}

bool is_creation_club_plugin_name(std::string_view name) {
  const auto lower = ascii_lower(basename_view(name));
  return lower.starts_with("cc") &&
         (lower.ends_with(".esm") || lower.ends_with(".esp") || lower.ends_with(".esl"));
}

bool is_official_master_plugin_name(std::string_view name) {
  const auto lower = ascii_lower(basename_view(name));
  for (const auto official : k_official_masters_ae) {
    if (lower == ascii_lower(official)) return true;
  }
  return false;
}

bool is_official_plugin_name(std::string_view name) {
  return is_official_master_plugin_name(name) || is_creation_club_plugin_name(name);
}

bool is_creation_club_archive_name(std::string_view name) {
  const auto lower = ascii_lower(basename_view(name));
  if (!lower.ends_with(".ba2") || lower.size() < 11u) return false;
  if (!lower.starts_with("cc") || lower.compare(5, 3, "fo4") != 0) return false;
  return std::all_of(lower.begin() + 2, lower.begin() + 5, is_ascii_alpha) &&
         std::all_of(lower.begin() + 8, lower.begin() + 11, is_ascii_digit);
}

bool is_official_archive_name(std::string_view name) {
  const auto lower = ascii_lower(basename_view(name));
  if (!lower.ends_with(".ba2")) return false;
  if (is_creation_club_archive_name(lower)) return true;
  for (const auto stem : k_official_archive_stems_ae) {
    if (lower.size() == stem.size() + 4u && lower.starts_with(stem)) return true;
    if (lower.size() > stem.size() + 3u && lower.starts_with(stem) &&
        lower.compare(stem.size(), 3, " - ") == 0) {
      return true;
    }
  }
  return false;
}

}  // namespace fo4::policy
