#pragma once

#include "fo4/core/constants.hpp"
#include "fo4/save/save_file.hpp"

#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>
#include <string>
#include <vector>

namespace fo4::save {

using fo4::k_player_base_form_id;
using fo4::k_player_ref_form_id;
inline constexpr std::uint32_t k_change_form_flag_form_flags = 0x00000001U;
inline constexpr std::size_t k_change_form_form_flags_size = 6U;
inline constexpr std::uint64_t k_max_change_form_uncompressed_bytes = std::uint64_t{64} * 1024U * 1024U;

enum class ChangeFormCompression : std::uint8_t {
  Uncompressed = 0,
  Zlib = 1,
  Unknown = 2,
};

enum class ChangeFormPayloadStatus : std::uint8_t {
  Ok = 0,
  OutOfBounds = 1,
  EmptyCompressedStream = 2,
  ExpansionLimitExceeded = 3,
  UnsupportedOrInvalidCompression = 4,
};

struct ChangeFormPayload {
  ChangeFormPayloadStatus status{ChangeFormPayloadStatus::Ok};
  ChangeFormCompression compression{ChangeFormCompression::Uncompressed};
  std::vector<std::byte> bytes;
  std::string error;

  bool ok() const noexcept { return status == ChangeFormPayloadStatus::Ok; }
};

enum class PlayerChangeFormRole : std::uint8_t {
  Other = 0,
  BaseNpc = 1,
  PlayerReference = 2,
};

struct NpcChangeFormCandidate {
  std::size_t change_form_index{0};
  std::uint32_t form_id{0};
  PlayerChangeFormRole role{PlayerChangeFormRole::Other};
  std::uint8_t form_type{0};
  std::uint8_t version{0};
  std::uint8_t length_size_code{0};
  std::uint32_t change_flags{0};
  std::uint32_t stored_length{0};
  std::uint32_t uncompressed_length{0};
  bool compressed{false};
  ChangeFormPayloadStatus payload_status{ChangeFormPayloadStatus::Ok};
  ChangeFormCompression compression{ChangeFormCompression::Uncompressed};
  std::size_t payload_size{0};
  bool has_form_flags_bit{false};
  std::string error;
};

enum class NpcAppearanceDecodeStatus : std::uint8_t {
  NotFound = 0,
  OutOfBounds = 1,
  EmptyCompressedStream = 2,
  ExpansionLimitExceeded = 3,
  UnsupportedCompression = 4,
  EmptyPayload = 5,
  LayoutUnverified = 6,
};

struct NpcAppearanceDecodeResult {
  NpcAppearanceDecodeStatus status{NpcAppearanceDecodeStatus::NotFound};
  std::optional<NpcChangeFormCandidate> candidate;
  std::vector<std::byte> extracted_payload;
  std::string diagnostic;

  // Invariant: false until the NPC_ change form binary layout (G-A-R-D-E-N/GardenTools#2226) is established.
  bool ok() const noexcept { return false; }
};

// Invariant: bounds-checks the change form slice; uncompressed payloads are returned verbatim,
// and compressed payloads are inflated via zlib only when within expansion bounds and matching uncompressed_length.
ChangeFormPayload extract_change_form_payload(std::span<const std::byte> file_bytes,
                                              const ChangeFormHeader& form);

// Invariant: matches on resolved form id via find_change_forms, never on form_type.
std::vector<NpcChangeFormCandidate> inspect_npc_change_forms(std::span<const std::byte> file_bytes,
                                                             const SaveFile& save,
                                                             std::uint32_t form_id);

// Invariant: inspects both player base NPC_ (0x00000007) and player ACHR ref (0x00000014) in deterministic order.
std::vector<NpcChangeFormCandidate> inspect_player_change_forms(std::span<const std::byte> file_bytes,
                                                                const SaveFile& save);

// Invariant: fails closed without guessing unverified binary offsets; validates lookup, bounds, compression,
// and non-empty payload before returning LayoutUnverified with exact framing diagnostics (#2226).
NpcAppearanceDecodeResult decode_npc_change_form_appearance(std::span<const std::byte> file_bytes,
                                                            const SaveFile& save,
                                                            std::uint32_t form_id);

}  // namespace fo4::save
