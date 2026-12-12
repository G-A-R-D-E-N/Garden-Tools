#pragma once

#include <cstddef>
#include <span>
#include <vector>

namespace fo4::audio {

struct FuzParts {
  std::span<const std::byte> lip;
  std::span<const std::byte> audio;
};

// Invariant: the audio must already be the codec the game reads (XWMA); no conversion happens here.
std::vector<std::byte> pack_fuz(std::span<const std::byte> lip, std::span<const std::byte> audio);

// Invariant: the returned spans point into `fuz`, which must outlive them; a bad container throws parse_error.
FuzParts unpack_fuz(std::span<const std::byte> fuz);

}  // namespace fo4::audio
