#include "fo4/audio/sound_container.hpp"

#include "fo4/audio/lip_file.hpp"
#include "fo4/io/atomic_write.hpp"
#include "fo4/io/file_io.hpp"
#include "fo4/io/path_text.hpp"

#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <stdexcept>
#include <string>
#include <string_view>
#include <system_error>
#include <utility>
#include <vector>

namespace fo4::audio {
namespace {

constexpr std::uintmax_t k_max_lip_wav_bytes = 512ULL * 1024ULL * 1024ULL;

std::string lower_ascii(std::string_view value) {
  std::string out(value);
  for (auto& ch : out) {
    if (ch >= 'A' && ch <= 'Z') ch = static_cast<char>(ch - 'A' + 'a');
  }
  return out;
}

}  // namespace

void pack_fuz_files(const std::filesystem::path& xwm_path,
                    const std::optional<std::filesystem::path>& lip_path,
                    const std::filesystem::path& output_path) {
  const auto lip_bytes = lip_path ? io::read_file_bytes(*lip_path) : std::vector<std::byte>{};
  const auto xwm_bytes = io::read_file_bytes(xwm_path);
  const auto packed = pack_fuz(lip_bytes, xwm_bytes);
  io::write_file_atomic(output_path, packed);
}

UnpackFuzResult unpack_fuz_file(const std::filesystem::path& fuz_path,
                                const std::filesystem::path& xwm_output,
                                const std::filesystem::path& lip_output) {
  const auto source = io::read_file_bytes(fuz_path);
  const auto parts = unpack_fuz(source);
  io::write_file_atomic(xwm_output, parts.audio);
  UnpackFuzResult result{};
  if (!parts.lip.empty()) {
    io::write_file_atomic(lip_output, parts.lip);
    result.has_lip = true;
  }
  return result;
}

std::expected<GenerateLipFileResult, AudioOpError> generate_lip_file(
    const std::filesystem::path& wav_source,
    std::string_view text,
    const std::filesystem::path& target) {
  std::error_code ec;
  if (!std::filesystem::is_regular_file(wav_source, ec)) {
    return std::unexpected(AudioOpError{"AudioSourceNotFound", "Source not found: " + io::utf8(wav_source)});
  }
  if (lower_ascii(io::utf8(target.extension())) != ".lip") {
    return std::unexpected(AudioOpError{"LipOutputExtension", "The lip output must end in .lip: " + io::utf8(target)});
  }
  if (io::same_file(target, wav_source)) {
    return std::unexpected(
        AudioOpError{"AudioOutputMatchesSource", "Refusing to overwrite the source audio file: " + io::utf8(wav_source)});
  }

  std::vector<std::byte> bytes;
  try {
    bytes = io::read_file_bytes(wav_source, k_max_lip_wav_bytes);
  } catch (const std::length_error&) {
    return std::unexpected(AudioOpError{
        "AudioSourceUnreadable", "Could not read the source audio (missing or over 512 MiB): " + io::utf8(wav_source)});
  } catch (const std::exception&) {
    return std::unexpected(AudioOpError{"AudioSourceUnreadable", "Could not read the source audio: " + io::utf8(wav_source)});
  }

  auto generated = generate_lip(bytes, text);
  if (!generated) {
    return std::unexpected(AudioOpError{"LipGenerateFailed", generated.error()});
  }
  try {
    const auto parent = std::filesystem::absolute(target).parent_path();
    if (!parent.empty()) std::filesystem::create_directories(parent);
    io::write_file_atomic(target, write_lip(*generated));
  } catch (const std::exception& ex) {
    return std::unexpected(AudioOpError{"LipWriteFailed", ex.what()});
  }
  return GenerateLipFileResult{generated->frame_count};
}

std::expected<SoundPreview, std::string> decode_sound_preview_file(const std::filesystem::path& path,
                                                                   std::uintmax_t max_source_bytes,
                                                                   std::size_t max_wav_bytes) {
  std::error_code ec;
  const auto size = std::filesystem::file_size(path, ec);
  if (ec) {
    return std::unexpected("Could not read " + io::utf8(path) + ": " + ec.message());
  }
  if (size > max_source_bytes) {
    return std::unexpected("The sound file is too large to preview");
  }
  try {
    const auto bytes = io::read_file_bytes(path, max_source_bytes);
    const auto sound = decode_sound(bytes);
    auto wav = encode_wav(sound);
    if (wav.size() > max_wav_bytes) {
      return std::unexpected("The decoded sound is too long to preview");
    }
    const std::size_t frame_bytes = static_cast<std::size_t>(sound.channels) * (sound.bits_per_sample / 8U);
    const std::size_t data_bytes = sound.pcm.size() - sound.pcm.size() % frame_bytes;
    const double seconds = static_cast<double>(data_bytes) / static_cast<double>(frame_bytes * sound.sample_rate);
    return SoundPreview{std::move(wav), seconds, sound.sample_rate, sound.channels, sound.bad_packets};
  } catch (const std::exception& ex) {
    return std::unexpected(std::string("The sound could not be decoded: ") + ex.what());
  }
}

}  // namespace fo4::audio
