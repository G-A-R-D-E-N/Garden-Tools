#include "fo4/audio/fuz.hpp"

#include "fo4/audio/lip_file.hpp"
#include "fo4/core/error.hpp"

#include <cstdint>
#include <limits>

namespace fo4::audio {
namespace {

constexpr std::size_t k_fuz_header_size = 12;

void put_u32(std::vector<std::byte>& out, std::uint32_t value) {
  for (unsigned shift = 0; shift < 32; shift += 8) {
    out.push_back(static_cast<std::byte>((value >> shift) & 0xFFu));
  }
}

}  // namespace

std::vector<std::byte> pack_fuz(std::span<const std::byte> lip, std::span<const std::byte> audio) {
  if (lip.size() > std::numeric_limits<std::uint32_t>::max()) {
    throw parse_error(0, "lip block is too large for a FUZE container");
  }
  std::vector<std::byte> out;
  out.reserve(k_fuz_header_size + lip.size() + audio.size());
  for (const char letter : {'F', 'U', 'Z', 'E'}) out.push_back(static_cast<std::byte>(letter));
  put_u32(out, 1);
  put_u32(out, static_cast<std::uint32_t>(lip.size()));
  out.insert(out.end(), lip.begin(), lip.end());
  out.insert(out.end(), audio.begin(), audio.end());
  return out;
}

FuzParts unpack_fuz(std::span<const std::byte> fuz) {
  const auto lip = fuz_lip_block(fuz);
  return {lip, fuz.subspan(k_fuz_header_size + lip.size())};
}

}  // namespace fo4::audio
