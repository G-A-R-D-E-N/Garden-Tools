#pragma once

#include <cstddef>
#include <cstdint>
#include <span>
#include <string>
#include <vector>

namespace fo4::save {

inline constexpr std::uint32_t k_f4se_cosave_format_version = 1U;

struct F4seChunkHeader {
  std::uint32_t type{0};
  std::uint32_t version{0};
  std::uint32_t length{0};
  std::size_t data_offset{0};
};

struct F4sePluginDirectory {
  std::uint32_t uid{0};
  std::uint32_t chunk_count{0};
  std::uint32_t length{0};
  std::size_t data_offset{0};
  std::vector<F4seChunkHeader> chunks;
};

struct F4seCosave {
  std::uint32_t format_version{0};
  std::uint32_t f4se_version{0};
  std::uint32_t runtime_version{0};
  std::uint32_t plugin_count{0};
  std::vector<F4sePluginDirectory> plugins;

  const F4sePluginDirectory* find_plugin(std::uint32_t uid) const noexcept;

  static std::span<const std::byte> chunk_bytes(std::span<const std::byte> file_bytes,
                                                const F4seChunkHeader& chunk) noexcept;

  static std::string format_tag(std::uint32_t tag);
};

// Invariant: `out` is untouched on failure; plugin and chunk lengths are bounds-checked.
bool parse_f4se_cosave(std::span<const std::byte> bytes, F4seCosave& out, std::string& error);

}  // namespace fo4::save
