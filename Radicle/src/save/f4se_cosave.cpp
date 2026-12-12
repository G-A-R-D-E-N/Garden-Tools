#include "fo4/save/f4se_cosave.hpp"

#include "fo4/binary/cursor.hpp"
#include "fo4/core/error.hpp"

#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <string>
#include <utility>

namespace fo4::save {

namespace {

constexpr char k_f4se_magic[] = "F4SE";
constexpr std::size_t k_f4se_magic_size = sizeof(k_f4se_magic) - 1U;
constexpr std::size_t k_plugin_header_size = 12U;
constexpr std::size_t k_chunk_header_size = 12U;

F4seCosave read_cosave(std::span<const std::byte> bytes) {
  if (bytes.size() < k_f4se_magic_size || std::memcmp(bytes.data(), k_f4se_magic, k_f4se_magic_size) != 0) {
    throw parse_error(0, "not an F4SE co-save: bad magic");
  }

  binary::Cursor in(bytes);
  in.read_bytes(k_f4se_magic_size);

  F4seCosave out;
  out.format_version = in.read_u32();
  if (out.format_version == 0U || out.format_version > k_f4se_cosave_format_version) {
    throw parse_error(4, "unsupported F4SE co-save format version " + std::to_string(out.format_version));
  }
  out.f4se_version = in.read_u32();
  out.runtime_version = in.read_u32();
  out.plugin_count = in.read_u32();

  if (static_cast<std::uint64_t>(out.plugin_count) * k_plugin_header_size > in.remaining()) {
    throw parse_error(in.absolute_offset(), "F4SE co-save plugin count exceeds remaining file size");
  }

  out.plugins.reserve(out.plugin_count);
  for (std::uint32_t p = 0; p < out.plugin_count; ++p) {
    F4sePluginDirectory plugin;
    plugin.uid = in.read_u32();
    plugin.chunk_count = in.read_u32();
    plugin.length = in.read_u32();
    plugin.data_offset = in.absolute_offset();

    if (plugin.length > in.remaining()) {
      throw parse_error(plugin.data_offset, "F4SE plugin block length exceeds file size");
    }
    const auto plugin_payload = in.read_bytes(plugin.length);
    binary::Cursor chunk_in(plugin_payload, plugin.data_offset);

    if (static_cast<std::uint64_t>(plugin.chunk_count) * k_chunk_header_size > chunk_in.remaining()) {
      throw parse_error(chunk_in.absolute_offset(), "F4SE plugin chunk count exceeds plugin block size");
    }

    plugin.chunks.reserve(plugin.chunk_count);
    for (std::uint32_t c = 0; c < plugin.chunk_count; ++c) {
      F4seChunkHeader chunk;
      chunk.type = chunk_in.read_u32();
      chunk.version = chunk_in.read_u32();
      chunk.length = chunk_in.read_u32();
      chunk.data_offset = chunk_in.absolute_offset();
      if (chunk.length > chunk_in.remaining()) {
        throw parse_error(chunk.data_offset, "F4SE chunk payload exceeds plugin block size");
      }
      chunk_in.read_bytes(chunk.length);
      plugin.chunks.push_back(chunk);
    }

    if (!chunk_in.at_end()) {
      throw parse_error(chunk_in.absolute_offset(), "F4SE plugin block has trailing unread bytes");
    }
    out.plugins.push_back(std::move(plugin));
  }

  return out;
}

}  // namespace

const F4sePluginDirectory* F4seCosave::find_plugin(std::uint32_t uid) const noexcept {
  for (const auto& plugin : plugins) {
    if (plugin.uid == uid) {
      return &plugin;
    }
  }
  return nullptr;
}

std::span<const std::byte> F4seCosave::chunk_bytes(std::span<const std::byte> file_bytes,
                                                   const F4seChunkHeader& chunk) noexcept {
  if (chunk.data_offset > file_bytes.size() || chunk.length > file_bytes.size() - chunk.data_offset) {
    return {};
  }
  return file_bytes.subspan(chunk.data_offset, chunk.length);
}

std::string F4seCosave::format_tag(std::uint32_t tag) {
  char chars[4] = {
      static_cast<char>(tag & 0xFFU),
      static_cast<char>((tag >> 8) & 0xFFU),
      static_cast<char>((tag >> 16) & 0xFFU),
      static_cast<char>((tag >> 24) & 0xFFU),
  };
  bool printable = true;
  for (const char ch : chars) {
    const auto uch = static_cast<unsigned char>(ch);
    if (uch < 0x20U || uch > 0x7EU) {
      printable = false;
      break;
    }
  }
  if (printable) {
    return std::string(chars, 4U);
  }
  char hex[16];
  std::snprintf(hex, sizeof(hex), "0x%08X", static_cast<unsigned int>(tag));
  return std::string(hex);
}

bool parse_f4se_cosave(std::span<const std::byte> bytes, F4seCosave& out, std::string& error) {
  try {
    F4seCosave parsed = read_cosave(bytes);
    out = std::move(parsed);
    error.clear();
    return true;
  } catch (const parse_error& failure) {
    error = failure.parse_message() + " (offset " + std::to_string(failure.offset()) + ")";
    return false;
  }
}

}  // namespace fo4::save
