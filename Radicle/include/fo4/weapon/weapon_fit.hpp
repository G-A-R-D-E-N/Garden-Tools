#pragma once

#include <cstddef>
#include <cstdint>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace fo4::weapon {

// Invariant: weapon is the reference mesh and attachment is the mesh being moved (a scope, or a new weapon).
struct WeaponFiles {
  std::span<const std::byte> weapon{};
  std::span<const std::byte> attachment{};
  std::span<const std::byte> skeleton{};
  std::span<const std::byte> clip{};
  std::span<const std::byte> body{};
  std::span<const std::byte> base_clip{};
};

struct WeaponExport {
  std::vector<std::byte> nif;
  std::string report;
};

// Request mode is "scope", "fit", "propose" or "clipping"; throws std::invalid_argument for a bad request.
std::string weapon_report_json(const WeaponFiles& files, std::string_view request);

// Request mode is "scope" or "fit"; the returned NIF is the edited attachment.
WeaponExport weapon_export(const WeaponFiles& files, std::string_view request);

struct WeaponSheet {
  std::vector<std::uint8_t> png;
  std::string report;
};

// Request mode is absent, "fit" or "sheet"; draws the reference weapon beside the fitted new weapon at rest.
WeaponSheet weapon_sheet(const WeaponFiles& files, std::string_view request);

}  // namespace fo4::weapon
