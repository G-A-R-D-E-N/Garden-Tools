#include "fo4/save/npc_change_form.hpp"
#include "fo4/binary/zlib_bound.hpp"

#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <limits>
#include <span>
#include <string>
#include <utility>
#include <vector>
#include <zlib.h>

namespace fo4::save {

namespace {

std::string format_hex32(std::uint32_t value) {
  char buf[16];
  std::snprintf(buf, sizeof(buf), "0x%08X", static_cast<unsigned int>(value));
  return std::string(buf);
}

PlayerChangeFormRole classify_player_role(std::uint32_t form_id) noexcept {
  if (form_id == k_player_base_form_id) {
    return PlayerChangeFormRole::BaseNpc;
  }
  if (form_id == k_player_ref_form_id) {
    return PlayerChangeFormRole::PlayerReference;
  }
  return PlayerChangeFormRole::Other;
}

bool try_inflate_zlib_exact(std::span<const std::byte> compressed,
                            std::uint32_t uncompressed_length,
                            std::vector<std::byte>& out) {
  if (compressed.size() > static_cast<std::size_t>(std::numeric_limits<uInt>::max())) {
    return false;
  }
  std::vector<std::byte> inflated(static_cast<std::size_t>(uncompressed_length));
  z_stream stream{};
  if (inflateInit2(&stream, MAX_WBITS) != Z_OK) {
    return false;
  }
  stream.next_in = const_cast<Bytef*>(reinterpret_cast<const Bytef*>(compressed.data()));
  stream.avail_in = static_cast<uInt>(compressed.size());
  stream.next_out = reinterpret_cast<Bytef*>(inflated.data());
  stream.avail_out = static_cast<uInt>(inflated.size());

  const int rc = inflate(&stream, Z_FINISH);
  const auto consumed = static_cast<std::size_t>(stream.total_in);
  const auto produced = static_cast<std::size_t>(stream.total_out);
  inflateEnd(&stream);

  if (rc != Z_STREAM_END || consumed != compressed.size() || produced != uncompressed_length) {
    return false;
  }
  out = std::move(inflated);
  return true;
}

NpcChangeFormCandidate build_candidate(std::size_t index,
                                       std::uint32_t form_id,
                                       const ChangeFormHeader& form,
                                       const ChangeFormPayload& payload) {
  NpcChangeFormCandidate candidate;
  candidate.change_form_index = index;
  candidate.form_id = form_id;
  candidate.role = classify_player_role(form_id);
  candidate.form_type = form.form_type;
  candidate.version = form.version;
  candidate.length_size_code = form.length_size_code;
  candidate.change_flags = form.change_flags;
  candidate.stored_length = form.stored_length;
  candidate.uncompressed_length = form.uncompressed_length;
  candidate.compressed = form.is_compressed();
  candidate.payload_status = payload.status;
  candidate.compression = payload.compression;
  candidate.payload_size = payload.bytes.size();
  candidate.has_form_flags_bit = (form.change_flags & k_change_form_flag_form_flags) != 0U;
  candidate.error = payload.error;
  return candidate;
}

NpcAppearanceDecodeStatus map_payload_status(ChangeFormPayloadStatus status) noexcept {
  switch (status) {
    case ChangeFormPayloadStatus::OutOfBounds:
      return NpcAppearanceDecodeStatus::OutOfBounds;
    case ChangeFormPayloadStatus::EmptyCompressedStream:
      return NpcAppearanceDecodeStatus::EmptyCompressedStream;
    case ChangeFormPayloadStatus::ExpansionLimitExceeded:
      return NpcAppearanceDecodeStatus::ExpansionLimitExceeded;
    case ChangeFormPayloadStatus::UnsupportedOrInvalidCompression:
      return NpcAppearanceDecodeStatus::UnsupportedCompression;
    case ChangeFormPayloadStatus::Ok:
      return NpcAppearanceDecodeStatus::LayoutUnverified;
  }
  return NpcAppearanceDecodeStatus::UnsupportedCompression;
}

std::string build_unverified_layout_diagnostic(const NpcChangeFormCandidate& candidate) {
  return "NPC_ change form appearance layout is not established (G-A-R-D-E-N/GardenTools#2226): form_id=" +
         format_hex32(candidate.form_id) +
         ", form_type=" + std::to_string(candidate.form_type) +
         ", version=" + std::to_string(candidate.version) +
         ", change_flags=" + format_hex32(candidate.change_flags) +
         ", payload_size=" + std::to_string(candidate.payload_size);
}

}  // namespace

ChangeFormPayload extract_change_form_payload(std::span<const std::byte> file_bytes,
                                              const ChangeFormHeader& form) {
  ChangeFormPayload result;
  if (form.data_offset > file_bytes.size() || form.stored_length > file_bytes.size() - form.data_offset) {
    result.status = ChangeFormPayloadStatus::OutOfBounds;
    result.compression = ChangeFormCompression::Unknown;
    result.error = "ChangeForm payload slice is out of bounds";
    return result;
  }

  const auto raw = file_bytes.subspan(form.data_offset, form.stored_length);
  if (!form.is_compressed()) {
    result.status = ChangeFormPayloadStatus::Ok;
    result.compression = ChangeFormCompression::Uncompressed;
    result.bytes.assign(raw.begin(), raw.end());
    return result;
  }

  if (raw.empty()) {
    result.status = ChangeFormPayloadStatus::EmptyCompressedStream;
    result.compression = ChangeFormCompression::Unknown;
    result.error = "compressed ChangeForm carries no stored bytes";
    return result;
  }

  const std::uint64_t max_allowed =
      static_cast<std::uint64_t>(raw.size()) * binary::k_zlib_max_expansion + binary::k_zlib_slack_bytes;
  if (form.uncompressed_length > max_allowed || form.uncompressed_length > k_max_change_form_uncompressed_bytes) {
    result.status = ChangeFormPayloadStatus::ExpansionLimitExceeded;
    result.compression = ChangeFormCompression::Unknown;
    result.error = "compressed ChangeForm uncompressed_length exceeds safety limit";
    return result;
  }

  std::vector<std::byte> inflated;
  if (!try_inflate_zlib_exact(raw, form.uncompressed_length, inflated)) {
    result.status = ChangeFormPayloadStatus::UnsupportedOrInvalidCompression;
    result.compression = ChangeFormCompression::Unknown;
    result.error = "compressed ChangeForm payload is not a valid zlib stream matching uncompressed_length "
                   "(codec zlib vs LZ4 tracked in #2226)";
    return result;
  }

  result.status = ChangeFormPayloadStatus::Ok;
  result.compression = ChangeFormCompression::Zlib;
  result.bytes = std::move(inflated);
  return result;
}

std::vector<NpcChangeFormCandidate> inspect_npc_change_forms(std::span<const std::byte> file_bytes,
                                                             const SaveFile& save,
                                                             std::uint32_t form_id) {
  std::vector<NpcChangeFormCandidate> results;
  const auto indices = find_change_forms(save, form_id);
  results.reserve(indices.size());
  for (const std::size_t index : indices) {
    const auto& form = save.change_forms[index];
    const auto payload = extract_change_form_payload(file_bytes, form);
    results.push_back(build_candidate(index, form_id, form, payload));
  }
  return results;
}

std::vector<NpcChangeFormCandidate> inspect_player_change_forms(std::span<const std::byte> file_bytes,
                                                                const SaveFile& save) {
  auto results = inspect_npc_change_forms(file_bytes, save, k_player_base_form_id);
  auto ref_results = inspect_npc_change_forms(file_bytes, save, k_player_ref_form_id);
  results.reserve(results.size() + ref_results.size());
  for (auto& item : ref_results) {
    results.push_back(std::move(item));
  }
  return results;
}

NpcAppearanceDecodeResult decode_npc_change_form_appearance(std::span<const std::byte> file_bytes,
                                                            const SaveFile& save,
                                                            std::uint32_t form_id) {
  NpcAppearanceDecodeResult result;
  const auto indices = find_change_forms(save, form_id);
  if (indices.empty()) {
    result.status = NpcAppearanceDecodeStatus::NotFound;
    result.diagnostic = "no ChangeForm found for form_id=" + format_hex32(form_id);
    return result;
  }

  const std::size_t index = indices.front();
  const auto& form = save.change_forms[index];
  auto payload = extract_change_form_payload(file_bytes, form);
  result.candidate = build_candidate(index, form_id, form, payload);
  if (!payload.ok()) {
    result.status = map_payload_status(payload.status);
    result.diagnostic = payload.error;
    return result;
  }

  if (payload.bytes.empty()) {
    result.status = NpcAppearanceDecodeStatus::EmptyPayload;
    result.diagnostic = "ChangeForm payload is empty for form_id=" + format_hex32(form_id);
    return result;
  }

  result.status = NpcAppearanceDecodeStatus::LayoutUnverified;
  result.extracted_payload = std::move(payload.bytes);
  result.diagnostic = build_unverified_layout_diagnostic(*result.candidate);
  return result;
}

}  // namespace fo4::save
