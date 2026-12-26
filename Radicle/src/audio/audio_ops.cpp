#include "fo4/audio/sound_container.hpp"
#include "fo4/io/path_text.hpp"

#include <algorithm>
#include <array>
#include <cctype>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <set>
#include <span>
#include <string>
#include <string_view>

namespace fo4::audio {
namespace {

std::string lower_ascii(std::string_view value) {
  std::string out(value);
  std::ranges::transform(out, out.begin(), [](unsigned char c) {
    return static_cast<char>(std::tolower(c));
  });
  return out;
}

std::uint16_t read_le16(const std::byte* data) noexcept {
  return static_cast<std::uint16_t>(std::to_integer<unsigned char>(data[0])) |
         static_cast<std::uint16_t>(static_cast<std::uint16_t>(std::to_integer<unsigned char>(data[1])) << 8U);
}

std::uint32_t read_le32(const std::byte* data) noexcept {
  return static_cast<std::uint32_t>(std::to_integer<unsigned char>(data[0])) |
         (static_cast<std::uint32_t>(std::to_integer<unsigned char>(data[1])) << 8U) |
         (static_cast<std::uint32_t>(std::to_integer<unsigned char>(data[2])) << 16U) |
         (static_cast<std::uint32_t>(std::to_integer<unsigned char>(data[3])) << 24U);
}

}  // namespace

bool is_supported_audio_extension(std::string_view extension) noexcept {
  static const std::set<std::string> k_extensions{
      ".wav", ".mp3", ".flac", ".ogg", ".oga", ".m4a", ".wma", ".aif", ".aiff", ".mp4", ".avi",
  };
  return k_extensions.contains(lower_ascii(extension));
}

std::expected<std::string, std::string> normalize_audio_extension(std::string_view extension) {
  auto clean = lower_ascii(extension);
  while (!clean.empty() && clean.front() == '.') {
    clean.erase(clean.begin());
  }
  if (clean.empty()) return std::string("wav");
  const auto plain = [](char c) { return (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9'); };
  if (clean.size() > 8 || !std::ranges::all_of(clean, plain)) {
    return std::unexpected("Invalid target extension '" + clean +
                           "': use 1 to 8 letters or digits, for example wav or mp3");
  }
  return clean;
}

bool is_pcm_wav_bytes(std::span<const std::byte> bytes) noexcept {
  if (bytes.size() < 12) return false;
  if (read_le32(bytes.data()) != 0x46464952U || read_le32(bytes.data() + 8) != 0x45564157U) {
    return false;
  }
  std::size_t offset = 12;
  while (offset + 8 <= bytes.size()) {
    const auto id = read_le32(bytes.data() + offset);
    const auto size = read_le32(bytes.data() + offset + 4);
    offset += 8;
    if (id == 0x20746D66U) {
      if (offset + 2 > bytes.size()) return false;
      const auto tag = read_le16(bytes.data() + offset);
      return tag == 1U || tag == 0xFFFEU;
    }
    const std::uint64_t step = static_cast<std::uint64_t>(size) + (size % 2U);
    if (step > bytes.size() - offset) return false;
    offset += static_cast<std::size_t>(step);
  }
  return false;
}

bool is_pcm_wav_file(const std::filesystem::path& path) {
  if (lower_ascii(io::utf8(path.extension())) != ".wav") return false;
  std::ifstream stream(path, std::ios::binary);
  if (!stream) return false;

  std::array<std::byte, 12> header{};
  stream.read(reinterpret_cast<char*>(header.data()), static_cast<std::streamsize>(header.size()));
  if (stream.gcount() != static_cast<std::streamsize>(header.size())) return false;
  if (read_le32(header.data()) != 0x46464952U || read_le32(header.data() + 8) != 0x45564157U) return false;

  std::array<std::byte, 8> chunk{};
  while (stream.read(reinterpret_cast<char*>(chunk.data()), static_cast<std::streamsize>(chunk.size()))) {
    const auto id = read_le32(chunk.data());
    const auto size = read_le32(chunk.data() + 4);
    if (id == 0x20746D66U) {
      std::array<std::byte, 2> format{};
      stream.read(reinterpret_cast<char*>(format.data()), static_cast<std::streamsize>(format.size()));
      if (stream.gcount() != static_cast<std::streamsize>(format.size())) return false;
      const auto tag = read_le16(format.data());
      return tag == 1U || tag == 0xFFFEU;
    }
    stream.seekg(static_cast<std::streamoff>(size + (size % 2U)), std::ios::cur);
    if (!stream) return false;
  }
  return false;
}

}  // namespace fo4::audio
