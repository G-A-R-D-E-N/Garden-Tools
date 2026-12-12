#pragma once

// Constraint: a .psg is `bpsg`, a u32 row count, that many 20-byte CSG rows, then the raw stream to EOF.
// Constraint: the CK's -CompressPSG copies the rows unchanged and deflates the stream in 64 KiB chunks into a `bcsg` container.

#include "fo4/previs/csg.hpp"

#include <cstddef>
#include <cstdint>
#include <span>
#include <string>
#include <vector>

namespace fo4::previs {

inline constexpr std::size_t k_psg_header_bytes = 8;

struct PsgFile {
  std::vector<CsgRow> rows;
  // Invariant: the stream a .csg inflates to, so a row's data offset indexes it directly.
  std::vector<std::byte> stream;
};

// Constraint: throws parse_error on a wrong magic or a row table that runs past the file.
PsgFile parse_psg(std::span<const std::byte> data);
std::vector<std::byte> write_psg(const PsgFile& file);

// Invariant: only a definite fault is an issue; a row whose vertex descriptor is unmeasured ends the layout check without a verdict.
std::vector<std::string> validate_psg(std::span<const std::byte> data);

CsgFile csg_from_psg(const PsgFile& file);

// Constraint: throws parse_error when validate_psg reports an issue, so a broken .psg never becomes a .csg.
std::vector<std::byte> compress_psg(std::span<const std::byte> psg);

}  // namespace fo4::previs
