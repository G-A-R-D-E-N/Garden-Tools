#pragma once

#include "fo4/archive/ba2_reader.hpp"
#include "fo4/io/sha256.hpp"
#include "real_data.hpp"

#include <nlohmann/json.hpp>

#include <cstddef>
#include <filesystem>
#include <fstream>
#include <stdexcept>
#include <string>
#include <string_view>
#include <vector>

namespace fo4::test {

inline constexpr std::string_view kVanillaCharacterSkeleton = "Meshes/Actors/Character/CharacterAssets/skeleton.hkx";
inline constexpr std::string_view kVanillaTurnClip = "Meshes/Actors/RadRoach/Animations/TurnLeft90.hkx";
inline constexpr std::string_view kVanillaLosslessClip =
    "Meshes/Actors/Character/Animations/Paired/PairedKill2HMBashKneeAndHead_AttackerLead.hkx";
inline constexpr std::string_view kVanillaTurretClip = "Meshes/Actors/Turret/Animations/Mounted/Idle_WeapReady.hkx";
inline constexpr std::string_view kVanillaTurretMountedSkeleton =
    "Meshes/Actors/Turret/CharacterAssets/TurretMountedSkeleton.hkx";
inline constexpr std::string_view kVanillaTurretStandingSkeleton =
    "Meshes/Actors/Turret/CharacterAssets/TurretStandingSkeleton.hkx";
inline constexpr std::string_view kVanillaTurretMesh = "Meshes/Actors/Turret/CharacterAssets/TurretMounted.nif";

inline nlohmann::json vanilla_hkx_manifest() {
  std::ifstream in(std::filesystem::path(FO4_TESTDATA_DIR) / "hkx" / "vanilla" / "manifest.json");
  return nlohmann::json::parse(in);
}

// Constraint: an empty result means `bytes` holds `entry` as extracted from the archive testdata/hkx/vanilla/manifest.json names; otherwise it is the skip reason. A hash mismatch fails the test here.
inline std::string read_vanilla_hkx(std::string_view entry, std::vector<std::byte>& bytes) {
  bytes.clear();
  std::string archive_name;
  std::string sha256;
  const auto manifest = vanilla_hkx_manifest();
  for (const auto& row : manifest.at("files")) {
    if (row.at("path").get<std::string>() != entry) continue;
    archive_name = row.at("archive").get<std::string>();
    sha256 = row.at("sha256").get<std::string>();
  }
  if (archive_name.empty()) throw std::logic_error(std::string(entry) + " is not listed in testdata/hkx/vanilla/manifest.json");

  const auto data = fo4_data_dir();
  if (!data) return "set FO4_DATA_DIR to a Fallout 4 Data folder with Far Harbor";
  if (!std::filesystem::exists(*data / archive_name)) return archive_name + " is not installed";
  const auto reader = fo4::archive::Ba2Reader::open(*data / archive_name);
  const auto index = reader.find(entry);
  if (!index) return std::string(entry) + " is not in " + archive_name;
  bytes = reader.extract(*index);
  EXPECT_EQ(fo4::io::sha256_hex(bytes), sha256) << entry;
  return {};
}

}  // namespace fo4::test
